#include "city/HouseStyle.h"

#include <cmath>
#include <cstdlib>

namespace tt {

namespace {

const char* kRoleNames[kRoleCount] = {"Wand", "Sockel", "Rahmen", "Glas", "Laden", "Tuer", "Akzent", "Metall",
                                      "Dach", "Schornstein", "Kasten", "Pflanze", "Bluete", "Markise",
                                      "Markise2", "Schild", "Fachwerk", "Stein", "Stamm", "Laub", "Laub2",
                                      "Ranke", "Ranke2", "Leuchte", "Schnee", "Eis", "Lack", "Reifen", "Ruecklicht"};

glm::vec3 hexToLinear(const char* hex) {
    unsigned long value = 0xC8C8C8;
    if (hex && hex[0] == '#') {
        value = std::strtoul(hex + 1, nullptr, 16);
    }
    auto lin = [](unsigned long v) { return std::pow(static_cast<float>(v & 0xFF) / 255.0f, 2.2f); };
    return {lin(value >> 16), lin(value >> 8), lin(value)};
}

// Grundpalette, von der die Varianten abgeleitet werden
Palette base(const char* name, const char* family) {
    Palette p;
    p.name = name;
    p.family = family;
    p.set(Role::Wall, "#d8cfc2").set(Role::Plinth, "#7d7268").set(Role::Frame, "#f3eee3")
        .set(Role::Glass, "#36424e").set(Role::Shutter, "#4d6b5a").set(Role::Door, "#5a3b28")
        .set(Role::Accent, "#ebe3d4").set(Role::Metal, "#2b2b30").set(Role::Roof, "#8a4a3c")
        .set(Role::Chimney, "#8a5a48").set(Role::Box, "#6b4a32").set(Role::Plant, "#3a5a36")
        .set(Role::Blossom, "#b3202c").set(Role::Awning, "#c8443c").set(Role::Awning2, "#f4ede0")
        .set(Role::Sign, "#2f3a46").set(Role::Timber, "#5a3a28").set(Role::Quoin, "#e4dacb")
        // Winter: Tannengrün im Blumenkasten, Ilex-Beeren, immergrüner Efeu, graue Rinde
        .set(Role::Trunk, "#5b4b40").set(Role::Leaf, "#2c4a2f").set(Role::Leaf2, "#3d6040")
        .set(Role::Ivy, "#2a4a2a").set(Role::Ivy2, "#3b5e36").set(Role::Lamp, "#ffd27a")
        .set(Role::Snow, "#e8eef7").set(Role::Ice, "#cfe7f3")
        .set(Role::Paint, "#a8323a").set(Role::Tyre, "#1e1e21").set(Role::TailLight, "#d01820");
    // Oberflächen: was für ein Material jede Rolle hat (Muster kommt aus dem Shader)
    p.surface(Role::Wall, Material::Plaster).surface(Role::Plinth, Material::Stone)
        .surface(Role::Frame, Material::Paint).surface(Role::Glass, Material::Glass)
        .surface(Role::Shutter, Material::Paint).surface(Role::Door, Material::Wood)
        .surface(Role::Accent, Material::Stone).surface(Role::Metal, Material::Metal)
        .surface(Role::Roof, Material::RoofTiles).surface(Role::Chimney, Material::Brick)
        .surface(Role::Box, Material::Wood).surface(Role::Awning, Material::Fabric)
        .surface(Role::Awning2, Material::Fabric).surface(Role::Sign, Material::Paint)
        .surface(Role::Timber, Material::Wood).surface(Role::Quoin, Material::Stone)
        .surface(Role::Trunk, Material::Bark).surface(Role::Lamp, Material::Emissive)
        .surface(Role::Leaf, Material::Needle).surface(Role::Leaf2, Material::Needle)
        .surface(Role::Ivy, Material::Needle).surface(Role::Ivy2, Material::Needle)
        .surface(Role::Snow, Material::Snow).surface(Role::Ice, Material::Ice)
        .surface(Role::Paint, Material::Paint).surface(Role::Tyre, Material::None).surface(Role::TailLight, Material::Emissive)
        .surface(Role::Blossom, Material::Paint);
    return p;
}

} // namespace

const char* roleName(Role role) { return kRoleNames[static_cast<size_t>(role)]; }

bool isFoliageRole(Role role) {
    return role == Role::Leaf || role == Role::Leaf2 || role == Role::Ivy || role == Role::Ivy2;
}

int pickNaturePalette(uint32_t random) { return pickPalette({"Natur"}, random * 7u); }

int gardenPalette(int variant) {
    static const std::vector<int> indices = [] {
        std::vector<int> out;
        const auto& list = builtinPalettes();
        for (size_t i = 0; i < list.size(); ++i) {
            if (list[i].family == "Garten") {
                out.push_back(static_cast<int>(i));
            }
        }
        return out;
    }();
    if (indices.empty()) {
        return 0;
    }
    return indices[static_cast<size_t>(std::abs(variant)) % indices.size()];
}

Role roleFromName(const std::string& name) {
    for (int i = 0; i < kRoleCount; ++i) {
        if (name == kRoleNames[i]) {
            return static_cast<Role>(i);
        }
    }
    return Role::Wall;
}

Palette& Palette::set(Role role, const char* hex) {
    colors[static_cast<size_t>(role)] = hexToLinear(hex);
    return *this;
}

// ===========================================================================
// Farbvarianten, nach Familien. Neue Variante: Block kopieren, Farben ändern.
// ===========================================================================
const std::vector<Palette>& builtinPalettes() {
    static const std::vector<Palette> palettes = [] {
        std::vector<Palette> list;

        // --- Backstein (Speicherstadt, Hanse) ---
        Palette b1 = base("Backstein rot", "Backstein");
        b1.set(Role::Wall, "#a34a36").set(Role::Plinth, "#6e5a4c").set(Role::Shutter, "#2f5a4c")
            .set(Role::Roof, "#5f9580").set(Role::Door, "#4a2f24").set(Role::Chimney, "#8a3e2c");
        b1.surface(Role::Wall, Material::Brick).surface(Role::Roof, Material::Copper);
        list.push_back(b1);
        Palette b2 = b1;
        b2.name = "Backstein dunkel";
        b2.set(Role::Wall, "#7f3528").set(Role::Roof, "#4e5a60").set(Role::Shutter, "#1f3d48")
            .set(Role::Awning, "#2f5a4c");
        b2.surface(Role::Roof, Material::RoofTiles); // Schiefergrau: Ziegelreihen
        list.push_back(b2);
        Palette b3 = b1;
        b3.name = "Backstein hell";
        b3.set(Role::Wall, "#b9654a").set(Role::Roof, "#6a9c86").set(Role::Shutter, "#6b2a24")
            .set(Role::Awning, "#d8a03a");
        list.push_back(b3);
        Palette b4 = b1;
        b4.name = "Klinker braun";
        b4.set(Role::Wall, "#8c5a40").set(Role::Roof, "#3f4a4e").set(Role::Frame, "#ffffff")
            .set(Role::Awning, "#3a6b8c");
        b4.surface(Role::Roof, Material::RoofTiles);
        list.push_back(b4);

        // --- Putz (bunte Stadthäuser) ---
        const char* walls[] = {"#f2c4b2", "#f3dfa2", "#bfdcc8", "#bcd3e6", "#f1ece2", "#e8b9c4"};
        const char* shutters[] = {"#86b4c8", "#5d8a6a", "#c8705a", "#4f6f9a", "#7a8a5a", "#6d8fa6"};
        const char* roofs[] = {"#b8604f", "#9a4c3c", "#a85a48", "#7a5048", "#b06a52", "#8e4a40"};
        const char* names[] = {"Putz pfirsich", "Putz gelb", "Putz mint", "Putz hellblau", "Putz weiß", "Putz rosa"};
        for (int i = 0; i < 6; ++i) {
            Palette p = base(names[i], "Putz");
            p.set(Role::Wall, walls[i]).set(Role::Shutter, shutters[i]).set(Role::Roof, roofs[i])
                .set(Role::Door, shutters[(i + 2) % 6]).set(Role::Awning, roofs[(i + 3) % 6])
                .set(Role::Chimney, "#c9a596").set(Role::Plinth, "#a8988a").set(Role::Frame, "#fff8ee");
            list.push_back(p);
        }

        // --- Alpen (Holz, weißer Putz) ---
        Palette a1 = base("Alpen", "Alpen");
        a1.set(Role::Wall, "#efe9dd").set(Role::Plinth, "#8b8378").set(Role::Frame, "#6a4428")
            .set(Role::Shutter, "#7b4a2a").set(Role::Door, "#5a3820").set(Role::Accent, "#8a5a36")
            .set(Role::Roof, "#5b3d30").set(Role::Chimney, "#d9d2c4").set(Role::Box, "#7b4a2a");
        list.push_back(a1);
        Palette a2 = a1;
        a2.name = "Alpen Holz";
        a2.set(Role::Wall, "#a8754a").set(Role::Frame, "#efe9dd").set(Role::Shutter, "#3f5a3a")
            .set(Role::Roof, "#4a3a32");
        a2.surface(Role::Wall, Material::Wood); // Holzhaus
        list.push_back(a2);

        // --- Stuck (Londoner Reihenhäuser): weißer Putz, schwarze Gitter, Schieferdach ---
        const char* stWall[] = {"#f4f1ea", "#efe6d2", "#dcdcd8", "#f2ece0"};
        const char* stDoor[] = {"#1d1f24", "#1f2f4a", "#7a1f24", "#1f4a36"};
        const char* stNames[] = {"Stuck weiß", "Stuck creme", "Stuck grau", "Stuck elfenbein"};
        for (int i = 0; i < 4; ++i) {
            Palette p = base(stNames[i], "Stuck");
            p.set(Role::Wall, stWall[i]).set(Role::Door, stDoor[i]).set(Role::Frame, "#fbfaf6")
                .set(Role::Metal, "#16171a").set(Role::Roof, "#4a5058").set(Role::Chimney, "#b9a89a")
                .set(Role::Plinth, "#c9c4ba").set(Role::Accent, "#f7f4ee").set(Role::Shutter, "#2a2d33")
                .set(Role::Awning, stDoor[(i + 1) % 4]);
            list.push_back(p);
        }

        // --- Kalkstein (New York): Kalkstein, gelber und brauner Backstein ---
        Palette k1 = base("Kalkstein", "Kalkstein");
        k1.set(Role::Wall, "#cdbb9c").set(Role::Plinth, "#8f8576").set(Role::Frame, "#2c3a30")
            .set(Role::Accent, "#ddd0b8").set(Role::Roof, "#4e5052").set(Role::Metal, "#1c1d20")
            .set(Role::Awning, "#2c3a30").set(Role::Door, "#2a2420");
        k1.surface(Role::Wall, Material::Stone);
        list.push_back(k1);
        Palette k2 = k1;
        k2.name = "Backstein gelb";
        k2.set(Role::Wall, "#c49a66").set(Role::Frame, "#1f2428").set(Role::Awning, "#7a2a24");
        k2.surface(Role::Wall, Material::Brick);
        list.push_back(k2);
        Palette k3 = k1;
        k3.name = "Brownstone";
        k3.set(Role::Wall, "#6e4636").set(Role::Frame, "#e8e0d0").set(Role::Accent, "#8a5a48")
            .set(Role::Awning, "#1f3d48");
        k3.surface(Role::Wall, Material::Stone);
        list.push_back(k3);

        // --- Boulevard (Pariser Art): heller Kalkstein, graublaue Mansarddächer, schwarze Eisengitter ---
        const char* pbWall[] = {"#e6d9bf", "#eee4cf", "#dccbaa"};
        const char* pbAwning[] = {"#8a2a2a", "#2f4a3a", "#26344a"};
        const char* pbNames[] = {"Boulevard creme", "Boulevard hell", "Boulevard sand"};
        for (int i = 0; i < 3; ++i) {
            Palette p = base(pbNames[i], "Boulevard");
            p.set(Role::Wall, pbWall[i]).set(Role::Plinth, "#b9ab90").set(Role::Frame, "#f4efe4")
                .set(Role::Accent, "#f1e9d8").set(Role::Roof, "#5f6b7a").set(Role::Metal, "#1b1d22")
                .set(Role::Chimney, "#c9b9a0").set(Role::Door, "#28313b").set(Role::Shutter, "#3a4048")
                .set(Role::Awning, pbAwning[i]).set(Role::Quoin, "#efe6d2");
            p.surface(Role::Wall, Material::Stone).surface(Role::Roof, Material::RoofTiles);
            list.push_back(p);
        }

        // --- Modern: glatter Putz, dunkle Metallrahmen ---
        const char* moWall[] = {"#eceae6", "#c9cbcc", "#4a4d52", "#d9cbb2"};
        const char* moFrame[] = {"#33363b", "#2a2c30", "#d9d6cf", "#3a3326"};
        const char* moNames[] = {"Modern weiß", "Modern grau", "Modern anthrazit", "Modern sand"};
        for (int i = 0; i < 4; ++i) {
            Palette p = base(moNames[i], "Modern");
            p.set(Role::Wall, moWall[i]).set(Role::Frame, moFrame[i]).set(Role::Plinth, "#6a6c70")
                .set(Role::Accent, i == 2 ? "#8a8c90" : "#f4f3f0").set(Role::Metal, "#2a2c30")
                .set(Role::Door, moFrame[i]).set(Role::Awning, "#3a3d42").set(Role::Roof, "#55585c");
            p.surface(Role::Frame, Material::Metal).surface(Role::Accent, Material::Plaster);
            list.push_back(p);
        }

        // --- Bunt (dichte Altstadt am Hang): kräftige Farben, Terrakotta-Dächer ---
        const char* buWall[] = {"#d9835a", "#6fb3ad", "#e7c25e"};
        const char* buNames[] = {"Bunt terrakotta", "Bunt türkis", "Bunt gelb"};
        for (int i = 0; i < 3; ++i) {
            Palette p = base(buNames[i], "Bunt");
            p.set(Role::Wall, buWall[i]).set(Role::Roof, "#c4643c").set(Role::Frame, "#f6f0e4")
                .set(Role::Door, buWall[(i + 1) % 3]).set(Role::Plinth, "#9a8a7a")
                .set(Role::Metal, "#4a6a8c").set(Role::Awning, buWall[(i + 2) % 3]);
            list.push_back(p);
        }

        // --- Natur (Winter): Fichtengrün in Nuancen, Rinde grau bis braun, rote Hagebutten ---
        const char* leaf[] = {"#2b4a2e", "#22402a", "#35583a", "#2e4b36", "#3a5638"};
        const char* leaf2[] = {"#3f6642", "#355a3a", "#4a7048", "#3e6248", "#566c42"};
        const char* bark[] = {"#5b4b40", "#4a3d35", "#6a5c50", "#575049", "#64503f"};
        const char* natNames[] = {"Natur Fichte", "Natur dunkel", "Natur hell", "Natur blau", "Natur alt"};
        for (int i = 0; i < 5; ++i) {
            Palette n = base(natNames[i], "Natur");
            n.set(Role::Leaf, leaf[i]).set(Role::Leaf2, leaf2[i]).set(Role::Trunk, bark[i])
                .set(Role::Blossom, i % 2 ? "#a3202c" : "#c0392b");
            list.push_back(n);
        }


        // --- Garten (Anbauten): Naturholz, weiße Rahmen, Farbe der Variante für Sitze, Rutschen, Buden ---
        struct GardenVariant {
            const char* name;
            const char* accent;
            const char* second;
            const char* fabric;
            const char* roof;
            Material roofMaterial;
        };
        const GardenVariant gv[] = {
            {"Garten rot", "#b8322a", "#2f6aa8", "#a82a22", "#4e3a33", Material::RoofTiles},
            {"Garten blau", "#2f64a8", "#d8a22c", "#2a5590", "#3c4552", Material::RoofTiles},
            {"Garten grün", "#3d7f48", "#c0392b", "#2f6a3a", "#4a4636", Material::RoofTiles},
            {"Garten gelb", "#d9a02a", "#3a6fae", "#c8902a", "#5e4430", Material::RoofTiles},
            {"Garten Kupfer", "#b8322a", "#2f6aa8", "#7a2a2a", "#5f9580", Material::Copper},
            {"Garten weiß", "#ece6d8", "#b8322a", "#ece6d8", "#6a3a30", Material::RoofTiles},
        };
        for (const GardenVariant& v : gv) {
            Palette g = base(v.name, "Garten");
            g.set(Role::Wall, "#7a4c30").set(Role::Plinth, "#cdb68c").set(Role::Frame, "#f2efe8")
                .set(Role::Glass, "#3c4c58").set(Role::Shutter, v.second).set(Role::Door, "#3f5e4a")
                .set(Role::Accent, v.accent).set(Role::Metal, "#2f3237").set(Role::Roof, v.roof)
                .set(Role::Box, "#c06a3c").set(Role::Plant, "#3a5a36").set(Role::Blossom, "#e07a2a")
                .set(Role::Awning, v.fabric).set(Role::Awning2, "#efe6d2").set(Role::Sign, "#ebe7de")
                .set(Role::Timber, "#a0703f").set(Role::Quoin, "#b9b1a5").set(Role::Trunk, "#4a3626")
                .set(Role::Leaf, "#2f5233").set(Role::Leaf2, "#4d7a45").set(Role::Lamp, "#ffd27a");
            g.surface(Role::Wall, Material::Wood).surface(Role::Plinth, Material::Gravel)
                .surface(Role::Shutter, Material::Paint).surface(Role::Door, Material::Paint)
                .surface(Role::Accent, Material::Paint).surface(Role::Roof, v.roofMaterial)
                .surface(Role::Box, Material::Paint).surface(Role::Sign, Material::Fabric)
                .surface(Role::Quoin, Material::Stone).surface(Role::Blossom, Material::Paint)
                .surface(Role::Glass, Material::ClearGlass).set(Role::Glass, "#9fbccb");
            if (std::string(v.name) == "Garten weiß") { // Wintergarten/Gewächshaus: Pflanzen, Boden, Möbel drinnen
                g.inside(Role::Leaf).inside(Role::Leaf2).inside(Role::Blossom).inside(Role::Box).inside(Role::Trunk)
                    .inside(Role::Accent).inside(Role::Shutter);
                g.set(Role::Shutter, "#33413a"); // Möbel und Lampen drinnen: dunkles Eisengrün
            }
            list.push_back(g);
        }

        // --- Fahrzeuge (tools/blender/vehicle_kit.py): Lack (glänzend, ohne Schnee), Dach (mit Schnee, zweifarbig
        //     möglich), Zweitfarbe (Akzent: Streifen, Zierfeld), Aufbau (Kasten), Rollläden (Laden), Scheiben, Chrom,
        //     Felgen (Rahmen), Kennzeichen (Wand), Blaulicht (Tuer, aus), Leuchtschild (Schild), Scheinwerfer, Rücklicht.
        //     Welche Farbe wie oft vorkommt, steht in src/game/VehicleCatalog.cpp (über den Namen).
        struct VehicleVariant {
            const char* name;
            const char* family;
            const char* paint;
            const char* roof;   // nullptr = wie Lack
            const char* accent; // nullptr = dunkle Zierleiste
            const char* box;    // Aufbau (Lkw, Rettungswagen); nullptr = wie Lack
            const char* sign;   // nullptr = warmes Gelb
        };
        const VehicleVariant vv[] = {
            // Alltagsfarben (häufig: Weiß, Schwarz, Silber, Grau)
            {"Auto weiß", "Fahrzeug", "#e9e8e3", nullptr, nullptr, nullptr, nullptr},
            {"Auto perlweiß", "Fahrzeug", "#f1eee6", nullptr, nullptr, nullptr, nullptr},
            {"Auto schwarz", "Fahrzeug", "#17181b", nullptr, nullptr, nullptr, nullptr},
            {"Auto silber", "Fahrzeug", "#a8acb1", nullptr, nullptr, nullptr, nullptr},
            {"Auto grau", "Fahrzeug", "#6b6f74", nullptr, nullptr, nullptr, nullptr},
            {"Auto anthrazit", "Fahrzeug", "#3a3d42", nullptr, nullptr, nullptr, nullptr},
            {"Auto dunkelblau", "Fahrzeug", "#1f2f55", nullptr, nullptr, nullptr, nullptr},
            {"Auto blau", "Fahrzeug", "#2b5aa0", nullptr, nullptr, nullptr, nullptr},
            {"Auto hellblau", "Fahrzeug", "#7fa6c8", nullptr, nullptr, nullptr, nullptr},
            {"Auto kobalt", "Fahrzeug", "#1c4fa8", nullptr, nullptr, nullptr, nullptr},
            {"Auto rot", "Fahrzeug", "#a4161e", nullptr, nullptr, nullptr, nullptr},
            {"Auto weinrot", "Fahrzeug", "#5e1a22", nullptr, nullptr, nullptr, nullptr},
            {"Auto dunkelgrün", "Fahrzeug", "#203d2e", nullptr, nullptr, nullptr, nullptr},
            {"Auto salbei", "Fahrzeug", "#7d8f78", nullptr, nullptr, nullptr, nullptr},
            {"Auto olivgrün", "Fahrzeug", "#59603c", nullptr, nullptr, nullptr, nullptr},
            {"Auto petrol", "Fahrzeug", "#24606a", nullptr, nullptr, nullptr, nullptr},
            {"Auto mint", "Fahrzeug", "#9fd0bd", nullptr, nullptr, nullptr, nullptr},
            {"Auto beige", "Fahrzeug", "#cbbd9c", nullptr, nullptr, nullptr, nullptr},
            {"Auto creme", "Fahrzeug", "#e6dcc0", nullptr, nullptr, nullptr, nullptr},
            {"Auto champagner", "Fahrzeug", "#b9a688", nullptr, nullptr, nullptr, nullptr},
            {"Auto braun", "Fahrzeug", "#5a3f2c", nullptr, nullptr, nullptr, nullptr},
            {"Auto bronze", "Fahrzeug", "#8a6a45", nullptr, nullptr, nullptr, nullptr},
            {"Auto gelb", "Fahrzeug", "#e0b22a", nullptr, nullptr, nullptr, nullptr},
            {"Auto orange", "Fahrzeug", "#d26a1e", nullptr, nullptr, nullptr, nullptr},
            // zweifarbig (Dach abgesetzt)
            {"Auto rot/weiß", "Fahrzeug", "#a4161e", "#ecebe4", nullptr, nullptr, nullptr},
            {"Auto mint/weiß", "Fahrzeug", "#8fc7b2", "#ecebe4", nullptr, nullptr, nullptr},
            {"Auto blau/weiß", "Fahrzeug", "#2b5aa0", "#ecebe4", nullptr, nullptr, nullptr},
            {"Auto gelb/schwarz", "Fahrzeug", "#e0b22a", "#17181b", nullptr, nullptr, nullptr},
            {"Auto grau/schwarz", "Fahrzeug", "#6b6f74", "#17181b", nullptr, nullptr, nullptr},
            // edle Lacke (Luxus, Sport)
            {"Edel tiefschwarz", "Edel", "#0e0f11", nullptr, nullptr, nullptr, nullptr},
            {"Edel nachtblau", "Edel", "#141d38", nullptr, nullptr, nullptr, nullptr},
            {"Edel britischgrün", "Edel", "#0f3524", nullptr, nullptr, nullptr, nullptr},
            {"Edel bordeaux", "Edel", "#4a0f18", nullptr, nullptr, nullptr, nullptr},
            {"Edel silbergrau", "Edel", "#8d9298", nullptr, nullptr, nullptr, nullptr},
            {"Sport rennrot", "Edel", "#c0101a", nullptr, "#17181b", nullptr, nullptr},
            {"Sport giallo", "Edel", "#f1c21b", nullptr, "#17181b", nullptr, nullptr},
            {"Sport orange", "Edel", "#e2571a", nullptr, "#17181b", nullptr, nullptr},
            {"Sport weiß", "Edel", "#f2f1ec", nullptr, "#17181b", nullptr, nullptr},
            // Oldtimer: Dach und Zierfeld in der Zweitfarbe
            {"Oldtimer creme/mint", "Oldtimer", "#e8dfc4", "#8fc7b2", "#8fc7b2", nullptr, nullptr},
            {"Oldtimer rot/creme", "Oldtimer", "#8e1c22", "#efe6cf", "#efe6cf", nullptr, nullptr},
            {"Oldtimer hellblau/weiß", "Oldtimer", "#8fb2cf", "#f0ede4", "#f0ede4", nullptr, nullptr},
            {"Oldtimer schwarz/bordeaux", "Oldtimer", "#141416", "#141416", "#5a1520", nullptr, nullptr},
            {"Oldtimer gelb/schwarz", "Oldtimer", "#e7c25a", "#1a1a1c", "#1a1a1c", nullptr, nullptr},
            // Dienste
            {"Taxi", "Dienst", "#ece0b8", nullptr, nullptr, nullptr, "#fff0a0"},
            {"Polizei", "Dienst", "#c9ccd0", "#ecedef", "#1b3f8f", nullptr, nullptr},
            {"Rettungswagen", "Dienst", "#f0f0ec", nullptr, "#d8361c", "#f0f0ec", nullptr},
            {"Feuerwehr", "Dienst", "#b3121a", nullptr, "#f2f2ee", "#b3121a", nullptr},
            {"Müllabfuhr", "Dienst", "#e9731c", nullptr, "#f2f2ee", "#e9731c", "#ffb020"},
            {"Winterdienst", "Dienst", "#e98a1c", nullptr, "#e98a1c", "#e98a1c", "#ffb020"},
            // Lastwagen: Fahrerhaus (Lack), Koffer (Kasten), Streifen (Akzent)
            {"Lkw weiß", "Lkw", "#ecebe4", nullptr, "#2b5aa0", "#ecebe4", nullptr},
            {"Lkw rot", "Lkw", "#a4161e", nullptr, "#a4161e", "#e9e8e3", nullptr},
            {"Lkw blau", "Lkw", "#1f2f55", nullptr, "#1f2f55", "#d8d9d6", nullptr},
            {"Lkw grün", "Lkw", "#2f5d45", nullptr, "#2f5d45", "#ece4cf", nullptr},
            // Busse und Lieferwagen
            {"Bus gelb", "Bus", "#e0b23a", nullptr, "#3a3d42", nullptr, "#f6d860"},
            {"Bus rot", "Bus", "#b0302c", nullptr, "#efe8d8", nullptr, "#f6d860"},
            {"Bus blau-weiß", "Bus", "#ecebe4", nullptr, "#1f4fa0", nullptr, "#f6d860"},
            {"Lieferwagen Post", "Lieferwagen", "#e6b422", nullptr, "#1f2124", nullptr, nullptr},
            {"Lieferwagen weiß", "Lieferwagen", "#e8e6e0", nullptr, "#2f6a3a", nullptr, nullptr},
            {"Lieferwagen grün", "Lieferwagen", "#3a5a3c", nullptr, "#e8e2d6", nullptr, nullptr},
            {"Lieferwagen rot", "Lieferwagen", "#a4161e", nullptr, "#ecebe4", nullptr, nullptr},
            {"Lieferwagen blau", "Lieferwagen", "#2b5aa0", nullptr, "#ecebe4", nullptr, nullptr},
            {"Lieferwagen silber", "Lieferwagen", "#a8acb1", nullptr, "#1f2f55", nullptr, nullptr},
        };
        for (const VehicleVariant& v : vv) {
            Palette c = base(v.name, v.family);
            // Dachlack ohne Schnee (Schornstein), die Schneedecke liegt als eigenes Teil darauf (Dach)
            c.set(Role::Paint, v.paint).set(Role::Chimney, v.roof ? v.roof : v.paint).set(Role::Roof, "#f2f4f7")
                .set(Role::Accent, v.accent ? v.accent : "#2a2b2e").set(Role::Box, v.box ? v.box : v.paint)
                .set(Role::Sign, v.sign ? v.sign : "#f6d860")
                .set(Role::Glass, "#2a3440").set(Role::Metal, "#c3c7cc").set(Role::Frame, "#b4b8be")
                .set(Role::Plinth, "#3b3532").set(Role::Lamp, "#fff4dc").set(Role::TailLight, "#c8141c")
                .set(Role::Tyre, "#1c1c1f").set(Role::Wall, "#ecebe4").set(Role::Door, "#1f4fd0")
                .set(Role::Shutter, "#b8bcc2");
            c.surface(Role::Paint, Material::CarPaint).surface(Role::Chimney, Material::CarPaint)
                .surface(Role::Roof, Material::Snow)
                .surface(Role::Accent, Material::CarPaint).surface(Role::Box, Material::Paint)
                .surface(Role::Frame, Material::CarPaint)
                .surface(Role::Tyre, Material::None).inside(Role::Tyre).surface(Role::Metal, Material::CarPaint).surface(Role::Plinth, Material::None) // keine Schneewehen an Rädern
                .surface(Role::Sign, Material::Emissive).surface(Role::Wall, Material::Paint)
                .surface(Role::Door, Material::Glass).surface(Role::Shutter, Material::Metal);
            list.push_back(c);
        }

        // --- Ampeln und Verkehrsschilder: Signalrot (Lack), Weiß (Wand), Gelb (Akzent), Schwarz (Reifen),
        //     Pfosten/Rückseite (Metall), Ampelgehäuse (Rahmen), Lichtscheiben (Tuer) ---
        {
            Palette t = base("Verkehrszeichen", "Verkehr");
            t.set(Role::Paint, "#c4161c").set(Role::Wall, "#f3f1ea").set(Role::Accent, "#f0b400")
                .set(Role::Tyre, "#141414").set(Role::Metal, "#a3a8ad").set(Role::Frame, "#2c3034")
                .set(Role::Door, "#16181a");
            t.surface(Role::Paint, Material::CarPaint).surface(Role::Wall, Material::CarPaint)
                .surface(Role::Accent, Material::CarPaint).surface(Role::Frame, Material::Paint)
                .surface(Role::Door, Material::Glass);
            list.push_back(t);
        }

        // --- Leute (tools/blender/people_kit.py): Rollen-Plätze siehe peopleRole in src/main.cpp.
        //     Haut (Wand), Haar (Sockel), Augen (Schild), Mantel (Rahmen), Besatz (Läden), Hose (Tür),
        //     Schuhe (Akzent), Mütze (Metall), Schal (Dach), Handschuhe (Schornstein), Tüte (Kasten),
        //     Schaufel: Stiel (Fachwerk), Blatt (Eckquader). Alles "drinnen": kein Schnee auf den Leuten.
        struct PersonVariant {
            const char* name;
            const char* coat;
            const char* trim;
            const char* pants;
            const char* shoes;
            const char* hat;
            const char* scarf;
            const char* gloves;
            const char* skin;
            const char* hair;
            const char* bag;
        };
        const PersonVariant pv[] = {
            {"Leute Kamel", "#a87f55", "#5b4636", "#2b2d33", "#3a2a20", "#8e1f24", "#b8302c", "#3a2a20", "#e9c4a8", "#4a3424", "#f2ece0"},
            {"Leute Marine", "#1f2b48", "#c9b48a", "#3b3f46", "#1c1c1e", "#d8d2c4", "#c9a23a", "#1c1c1e", "#f0cdb3", "#2a1f18", "#c8102e"},
            {"Leute Rot", "#a3242a", "#efe7d8", "#25272c", "#2a2420", "#efe7d8", "#ece4d4", "#efe7d8", "#d9a98a", "#6b4a2e", "#e3d7b8"},
            {"Leute Anthrazit", "#34363b", "#7a6a58", "#1f2a3a", "#2c2622", "#4f6d8a", "#4f6d8a", "#2c2622", "#c58c6a", "#1b1612", "#2f6a3a"},
            {"Leute Waldgrün", "#2f4a39", "#b79c6c", "#4a3d33", "#3b2b20", "#c06a2b", "#d68a3a", "#5a3d2a", "#ecc9ae", "#9a6a3a", "#f0e6cc"},
            {"Leute Senf", "#c79a2e", "#3b3a36", "#2b2d33", "#1d1d1f", "#2f3b55", "#2f3b55", "#2f3b55", "#8c5a3c", "#16110d", "#ffffff"},
            {"Leute Himmelblau", "#6f9cc4", "#ecebe6", "#2f3540", "#efefea", "#f2f0ea", "#e7e3da", "#f2f0ea", "#f3d6c2", "#d8b46a", "#d9302a"},
            {"Leute Schwarz", "#1a1b1e", "#5c5f66", "#1f2024", "#141415", "#9a1c2c", "#9a1c2c", "#141415", "#e2b393", "#2b211b", "#d9c7a0"},
            {"Leute Beere", "#6e2443", "#d9b9c8", "#2d2a33", "#2a2224", "#e7d6dc", "#e7d6dc", "#4a3238", "#f1d0b8", "#3d2a1c", "#f4efe6"},
            {"Leute Grau", "#8c8f94", "#3e4147", "#3a3f4a", "#25211e", "#b23a2a", "#e0d6bf", "#25211e", "#5f3d2b", "#0f0c0a", "#e6b422"},
            {"Leute Orange", "#d0622a", "#2b2b2e", "#30343c", "#2a2a2c", "#2b2b2e", "#2b2b2e", "#2b2b2e", "#f0c8aa", "#7a4c2a", "#3a6ea5"},
            {"Leute Petrol", "#215b63", "#e0c98f", "#2a2c31", "#3a2b22", "#e0c98f", "#e2ddd0", "#3a2b22", "#d4a080", "#4b3020", "#f2ece0"},
            {"Leute Creme", "#ddd2bb", "#6d5640", "#5a4a3c", "#4a3626", "#6d5640", "#8a2a2a", "#6d5640", "#eec6aa", "#b07a40", "#2f5a4c"},
            {"Leute Lila", "#4b3a6e", "#bba9d6", "#2b2a33", "#202024", "#bba9d6", "#e5c84a", "#202024", "#a86e4c", "#1d1511", "#eae2d6"},
            {"Leute Moos", "#6b7046", "#3e3424", "#3d3a33", "#3a2c1f", "#d5cbb4", "#7b2a24", "#3a2c1f", "#e3b898", "#5a3a22", "#c8a24a"},
            {"Leute Kinder", "#d9342b", "#f0d040", "#2b4f8a", "#2f3540", "#3a8a4a", "#f0d040", "#3a8a4a", "#f2d0b8", "#8a5a2a", "#f2f0ea"},
        };
        for (const PersonVariant& v : pv) {
            Palette c = base(v.name, "Leute");
            c.set(Role::Wall, v.skin).set(Role::Plinth, v.hair).set(Role::Sign, "#1a1614").set(Role::Frame, v.coat)
                .set(Role::Shutter, v.trim).set(Role::Door, v.pants).set(Role::Accent, v.shoes).set(Role::Metal, v.hat)
                .set(Role::Roof, v.scarf).set(Role::Chimney, v.gloves).set(Role::Box, v.bag)
                .set(Role::Timber, "#7a5a3a").set(Role::Quoin, "#2f4f6f");
            c.surface(Role::Wall, Material::None).surface(Role::Plinth, Material::Fabric).surface(Role::Sign, Material::Paint)
                .surface(Role::Frame, Material::Fabric).surface(Role::Shutter, Material::Fabric)
                .surface(Role::Door, Material::Fabric).surface(Role::Accent, Material::Paint)
                .surface(Role::Metal, Material::Fabric).surface(Role::Roof, Material::Fabric)
                .surface(Role::Chimney, Material::Fabric).surface(Role::Box, Material::Paint)
                .surface(Role::Timber, Material::Wood).surface(Role::Quoin, Material::Metal);
            for (Role r : {Role::Wall, Role::Plinth, Role::Sign, Role::Frame, Role::Shutter, Role::Door, Role::Accent,
                           Role::Metal, Role::Roof, Role::Chimney, Role::Box, Role::Timber, Role::Quoin}) {
                c.inside(r);
            }
            list.push_back(c);
        }
        // Schneemann und Schneebälle (Leute-Modelle): Schnee (Haut-Platz), Kohle, Karotte, Hut, Schal, Stöcke
        {
            Palette c = base("Schneemann", "Schneemann");
            c.set(Role::Wall, "#f3f4f6").set(Role::Sign, "#1a1614").set(Role::Accent, "#e0701e").set(Role::Metal, "#1b1b1e")
                .set(Role::Roof, "#b3262c").set(Role::Timber, "#5a3f28").set(Role::Plinth, "#f3f4f6").set(Role::Frame, "#f3f4f6");
            c.surface(Role::Wall, Material::None).surface(Role::Sign, Material::Paint).surface(Role::Accent, Material::Paint)
                .surface(Role::Metal, Material::Fabric).surface(Role::Roof, Material::Fabric).surface(Role::Timber, Material::Wood);
            for (Role r : {Role::Wall, Role::Plinth, Role::Sign, Role::Frame, Role::Accent, Role::Metal, Role::Roof, Role::Timber}) {
                c.inside(r);
            }
            list.push_back(c);
        }
        return list;
    }();
    return palettes;
}

// ===========================================================================
// Stil-Sätze: welche Bauteile und Regeln. Farben kommen getrennt aus der Palette.
// ===========================================================================
const std::vector<HouseStyle>& builtinStyles() {
    static const std::vector<HouseStyle> styles = [] {
        std::vector<HouseStyle> list;

        HouseStyle townhouse; // Stadthaus: alles ein bisschen, Fachwerk möglich
        townhouse.name = "Stadthaus";
        townhouse.roofs = {RoofKind::GableEaves, RoofKind::Hip, RoofKind::Mansard, RoofKind::GableFront};
        townhouse.timberChance = 0.25f;
        townhouse.bayChance = 0.25f;
        townhouse.balconyChance = 0.3f;
        list.push_back(townhouse);

        HouseStyle row = townhouse; // schmal, meist Giebel zur Straße, dicht an dicht
        row.name = "Reihenhaus";
        row.roofs = {RoofKind::GableFront, RoofKind::GableFront, RoofKind::GableFront, RoofKind::GableEaves,
                     RoofKind::Mansard};
        row.roofPitchDeg = 50.0f;
        row.roofOverhang = 0.15f;
        row.windowSpacing = 2.0f;
        row.windowMargin = 1.2f;
        row.shutterChance = 0.0f; // zu eng für Läden
        row.flowerBoxChance = 0.6f;
        row.chimneyPiece.clear();
        row.steppedGableChance = 0.4f; // Hanse-Treppengiebel
        row.timberChance = 0.2f;
        row.bayChance = 0.15f;
        row.balconyChance = 0.15f;
        row.archedGroundChance = 0.35f;
        row.quoinChance = 0.25f;
        row.ivyChance = 0.25f;
        list.push_back(row);

        HouseStyle block = townhouse; // Wohnblock / Wohnzeile: viele Fenster, Balkone, Erker, Türme
        block.name = "Wohnblock";
        block.roofs = {RoofKind::Flat, RoofKind::Flat, RoofKind::Mansard, RoofKind::Hip};
        block.windowSpacing = 2.3f;
        block.windowMargin = 1.2f;
        block.shutterPiece.clear();
        block.flowerBoxChance = 0.3f;
        block.balconyChance = 0.5f;
        block.bayChance = 0.45f;
        block.towerChance = 0.35f;
        block.timberChance = 0.0f;
        block.pairedWindowsChance = 0.35f;
        block.quoinChance = 0.4f;
        list.push_back(block);

        HouseStyle courtyard = townhouse; // Innenhof-Flügel: Satteldach oder Mansarde entlang des Flügels
        courtyard.name = "Innenhof";
        courtyard.roofs = {RoofKind::GableEaves, RoofKind::Mansard};
        courtyard.windowSpacing = 2.4f;
        courtyard.shutterPiece.clear();
        courtyard.flowerBoxChance = 0.25f;
        courtyard.roofPitchDeg = 38.0f;
        courtyard.timberChance = 0.0f;
        courtyard.towerChance = 0.3f;
        courtyard.bayChance = 0.3f;
        courtyard.ivyChance = 0.3f;
        list.push_back(courtyard);

        HouseStyle villa = townhouse; // großzügig: Walm- oder Mansarddach, Turm, Erker, Balkone
        villa.name = "Villa";
        villa.roofs = {RoofKind::Hip, RoofKind::Mansard, RoofKind::GableEaves};
        villa.windowSpacing = 2.8f;
        villa.flowerBoxChance = 0.8f;
        villa.roofPitchDeg = 35.0f;
        villa.roofOverhang = 0.6f;
        villa.towerChance = 0.5f;
        villa.bayChance = 0.5f;
        villa.balconyChance = 0.6f;
        villa.archedGroundChance = 0.6f;
        villa.timberChance = 0.0f;
        villa.ivyChance = 0.45f;
        list.push_back(villa);

        HouseStyle chalet = townhouse; // flaches Dach, weiter Überstand, Holzbalkone
        chalet.name = "Chalet";
        chalet.roofs = {RoofKind::GableEaves};
        chalet.roofPitchDeg = 28.0f;
        chalet.roofOverhang = 0.9f;
        chalet.flowerBoxChance = 0.9f;
        chalet.balconyChance = 0.8f;
        chalet.timberChance = 0.5f;
        chalet.dormerChance = 0.0f;
        list.push_back(chalet);

        HouseStyle hut = townhouse; // klein, kleine Fenster, ein Geschoss, oft Fachwerk
        hut.name = "Huette";
        hut.roofs = {RoofKind::GableEaves, RoofKind::Hip};
        hut.windowPiece = "window_small";
        hut.windowSpacing = 2.0f;
        hut.windowMargin = 1.0f;
        hut.shutterPiece.clear();
        hut.flowerBoxChance = 0.7f;
        hut.roofPitchDeg = 35.0f;
        hut.roofOverhang = 0.5f;
        hut.cornices = false;
        hut.timberChance = 0.6f;
        hut.dormerChance = 0.0f;
        hut.bayChance = 0.0f;
        hut.balconyChance = 0.0f;
        hut.ivyChance = 0.35f;
        list.push_back(hut);

        // --- Ausbaustufen ---------------------------------------------------------
        HouseStyle mansion = villa; // Herrenhaus: immer Turm, viele Erker und Balkone
        mansion.name = "Herrenhaus";
        mansion.roofs = {RoofKind::Mansard, RoofKind::Hip};
        mansion.towerChance = 1.0f;
        mansion.bayChance = 0.8f;
        mansion.balconyChance = 0.8f;
        mansion.archedGroundChance = 0.9f;
        mansion.quoinChance = 0.8f;
        mansion.floorHeight = 3.4f;
        mansion.ivyChance = 0.5f;
        list.push_back(mansion);

        HouseStyle commercial = block; // Geschäftshaus: Läden unten, ruhige Fensterreihen, Flachdach
        commercial.name = "Geschaeftshaus";
        commercial.roofs = {RoofKind::Flat};
        commercial.windowSpacing = 1.9f;
        commercial.windowMargin = 1.0f;
        commercial.pairedWindowsChance = 0.6f;
        commercial.flowerBoxPiece.clear();
        commercial.balconyChance = 0.0f;
        commercial.bayChance = 0.25f;
        commercial.towerChance = 0.0f;
        commercial.smallTopFloorChance = 0.6f;
        commercial.archedGroundChance = 0.0f;
        commercial.quoinChance = 0.5f;
        commercial.ivyChance = 0.0f;
        commercial.chimneyPiece.clear();
        list.push_back(commercial);

        HouseStyle tower = commercial; // Hochhaus / Wolkenkratzer: dichte, gleichmäßige Fensterraster
        tower.name = "Hochhaus";
        tower.floorHeight = 3.1f;
        tower.floorHeightJitter = 0.0f;
        tower.windowSpacing = 1.7f;
        tower.windowMargin = 0.9f;
        tower.pairedWindowsChance = 0.0f;
        tower.smallTopFloorChance = 0.0f;
        tower.bayChance = 0.0f;
        tower.shutterPiece.clear();
        tower.quoinChance = 0.0f;
        tower.cornices = true;
        tower.rooftopChance = 0.8f;
        list.push_back(tower);

        // --- Stadt-Stile ------------------------------------------------------------
        HouseStyle stucco = townhouse; // Londoner Stuck-Reihenhaus: Mansarde, Erker, schwarze Gitter
        stucco.name = "Stuckhaus";
        stucco.roofs = {RoofKind::Mansard, RoofKind::Mansard, RoofKind::Flat};
        stucco.floorHeight = 3.3f;
        stucco.floorHeightJitter = 0.03f;
        stucco.windowSpacing = 2.3f;
        stucco.shutterPiece.clear();
        stucco.flowerBoxChance = 0.15f;
        stucco.balconyChance = 0.7f;
        stucco.bayChance = 0.35f;
        stucco.archedGroundChance = 0.5f;
        stucco.pairedWindowsChance = 0.0f;
        stucco.smallTopFloorChance = 0.6f;
        stucco.dormerChance = 0.9f;
        stucco.towerChance = 0.0f;
        stucco.timberChance = 0.0f;
        stucco.quoinChance = 0.0f;
        stucco.steppedGableChance = 0.0f;
        stucco.ivyChance = 0.1f;
        stucco.rooftopChance = 0.4f;
        list.push_back(stucco);

        HouseStyle stuccoVilla = stucco; // frei stehend, Walmdach
        stuccoVilla.name = "Stuckvilla";
        stuccoVilla.roofs = {RoofKind::Hip, RoofKind::Mansard};
        stuccoVilla.roofPitchDeg = 32.0f;
        stuccoVilla.roofOverhang = 0.5f;
        stuccoVilla.bayChance = 0.6f;
        stuccoVilla.ivyChance = 0.35f;
        list.push_back(stuccoVilla);

        HouseStyle boulevard = stucco; // Pariser Wohnhaus: Steinfassade, Eisenbalkone, Mansarde mit Gauben
        boulevard.name = "Boulevard";
        boulevard.roofs = {RoofKind::Mansard};
        boulevard.floorHeight = 3.2f;
        boulevard.floorHeightJitter = 0.0f;
        boulevard.windowSpacing = 2.4f;
        boulevard.windowMargin = 1.2f;
        boulevard.shutterPiece.clear();
        boulevard.flowerBoxChance = 0.2f;
        boulevard.balconyChance = 0.9f;
        boulevard.bayChance = 0.0f;
        boulevard.archedGroundChance = 0.6f;
        boulevard.smallTopFloorChance = 0.0f;
        boulevard.pairedWindowsChance = 0.0f;
        boulevard.dormerChance = 1.0f;
        boulevard.quoinChance = 0.0f;
        boulevard.ivyChance = 0.03f;
        boulevard.rooftopChance = 0.0f;
        list.push_back(boulevard);

        HouseStyle tenement = commercial; // New Yorker Mietshaus: Flachdach, Wassertank, Gesimse
        tenement.name = "Mietshaus";
        tenement.floorHeight = 3.2f;
        tenement.windowSpacing = 1.9f;
        tenement.windowMargin = 1.0f;
        tenement.pairedWindowsChance = 0.3f;
        tenement.flowerBoxPiece = "flowerbox";
        tenement.flowerBoxChance = 0.1f;
        tenement.bayChance = 0.0f;
        tenement.quoinChance = 0.35f;
        tenement.smallTopFloorChance = 0.3f;
        tenement.archedGroundChance = 0.25f;
        tenement.ivyChance = 0.05f;
        tenement.rooftopChance = 0.8f;
        tenement.waterTowerChance = 0.65f;
        list.push_back(tenement);

        HouseStyle modern = block; // Moderne: glatte Kuben, Fensterbänder, durchgehende Balkone
        modern.name = "Moderne";
        modern.roofs = {RoofKind::Flat};
        modern.floorHeight = 3.0f;
        modern.floorHeightJitter = 0.0f;
        modern.cornices = false;
        modern.plinthHeight = 0.3f;
        modern.windowSpacing = 1.8f;
        modern.windowMargin = 1.0f;
        modern.shutterPiece.clear();
        modern.flowerBoxPiece.clear();
        modern.pairedWindowsChance = 0.7f;
        modern.balconyChance = 0.85f;
        modern.bayChance = 0.0f;
        modern.towerChance = 0.0f;
        modern.timberChance = 0.0f;
        modern.quoinChance = 0.0f;
        modern.archedGroundChance = 0.0f;
        modern.smallTopFloorChance = 0.0f;
        modern.dormerChance = 0.0f;
        modern.ivyChance = 0.05f;
        modern.chimneyPiece.clear();
        modern.rooftopChance = 0.9f;
        list.push_back(modern);

        HouseStyle modernVilla = modern;
        modernVilla.name = "Moderne Villa";
        modernVilla.windowSpacing = 2.2f;
        modernVilla.balconyChance = 0.6f;
        modernVilla.ivyChance = 0.2f;
        modernVilla.rooftopChance = 0.5f;
        list.push_back(modernVilla);

        HouseStyle cube = hut; // dichte Altstadt am Hang: kleine Würfelhäuser, Wassertanks auf dem Dach
        cube.name = "Wuerfelhaus";
        cube.roofs = {RoofKind::Flat, RoofKind::Flat, RoofKind::Flat, RoofKind::GableEaves};
        cube.floorHeight = 2.8f;
        cube.floorHeightJitter = 0.12f;
        cube.windowSpacing = 2.2f;
        cube.flowerBoxChance = 0.3f;
        cube.balconyChance = 0.3f;
        cube.timberChance = 0.0f;
        cube.ivyChance = 0.1f;
        cube.roofPitchDeg = 22.0f;
        cube.roofOverhang = 0.3f;
        cube.waterTankChance = 0.8f;
        cube.rooftopChance = 0.3f;
        list.push_back(cube);

        return list;
    }();
    return styles;
}

// ===========================================================================
// Welcher Gebäudetyp in der Stadt welchen Stil und welche Farbfamilien bekommt
// ===========================================================================
const std::vector<TypeLook>& builtinTypeLooks() {
    static const std::vector<TypeLook> looks = {
        {BuildingType::Hut, "Huette", {"Alpen"}, false},
        {BuildingType::House, "Stadthaus", {"Putz"}, false},
        {BuildingType::Villa, "Villa", {"Putz", "Alpen"}, false},
        {BuildingType::RowHouse, "Reihenhaus", {"Backstein", "Putz"}, true},
        {BuildingType::Courtyard, "Innenhof", {"Backstein"}, false},
        {BuildingType::Apartment, "Wohnblock", {"Backstein", "Putz"}, true},
        {BuildingType::Mansion, "Herrenhaus", {"Putz"}, false},
        {BuildingType::Commercial, "Geschaeftshaus", {"Backstein", "Putz"}, true},
        {BuildingType::Tower, "Hochhaus", {"Putz", "Backstein"}, true},
        {BuildingType::Skyscraper, "Hochhaus", {"Putz", "Backstein"}, true},
    };
    return looks;
}

// ===========================================================================
// Stadt-Stile: für jeden Gebäudetyp Stil-Satz, Farbfamilien, Farbe je Haus, Zusatzgeschosse.
// Neue Stadt: Block kopieren und anpassen.
// ===========================================================================
const std::vector<CityStyle>& builtinCityStyles() {
    using B = BuildingType;
    static const std::vector<CityStyle> cities = {
        {"Hansestadt", builtinTypeLooks()},
        {"Londoner Stuck",
         {{B::Hut, "Stuckhaus", {"Stuck"}, false},
          {B::House, "Stuckhaus", {"Stuck"}, false},
          {B::Villa, "Stuckvilla", {"Stuck"}, false},
          {B::RowHouse, "Stuckhaus", {"Stuck"}, false}, // ganze Zeile in einer Farbe
          {B::Courtyard, "Innenhof", {"Backstein"}, false},
          {B::Apartment, "Stuckhaus", {"Stuck", "Backstein"}, false, 1},
          {B::Mansion, "Stuckvilla", {"Stuck"}, false},
          {B::Commercial, "Geschaeftshaus", {"Stuck", "Backstein"}, true},
          {B::Tower, "Hochhaus", {"Stuck", "Modern"}, true},
          {B::Skyscraper, "Hochhaus", {"Modern"}, true}}},
        {"New York",
         {{B::Hut, "Mietshaus", {"Kalkstein"}, true},
          {B::House, "Mietshaus", {"Kalkstein"}, true, 1},
          {B::Villa, "Stadthaus", {"Kalkstein"}, false},
          {B::RowHouse, "Mietshaus", {"Kalkstein"}, true, 1}, // Brownstones
          {B::Courtyard, "Mietshaus", {"Kalkstein", "Backstein"}, true, 2},
          {B::Apartment, "Mietshaus", {"Kalkstein", "Backstein"}, true, 3},
          {B::Mansion, "Herrenhaus", {"Kalkstein"}, false},
          {B::Commercial, "Mietshaus", {"Kalkstein"}, true, 3},
          {B::Tower, "Hochhaus", {"Kalkstein", "Backstein"}, true},
          {B::Skyscraper, "Hochhaus", {"Kalkstein", "Modern"}, true}}},
        {"Alpendorf",
         {{B::Hut, "Huette", {"Alpen"}, true},
          {B::House, "Chalet", {"Alpen"}, true},
          {B::Villa, "Chalet", {"Alpen"}, false},
          {B::RowHouse, "Chalet", {"Alpen"}, true},
          {B::Courtyard, "Chalet", {"Alpen"}, true, -1},
          {B::Apartment, "Chalet", {"Alpen"}, true, -1},
          {B::Mansion, "Villa", {"Alpen"}, false},
          {B::Commercial, "Chalet", {"Alpen"}, true},
          {B::Tower, "Hochhaus", {"Putz"}, true},
          {B::Skyscraper, "Hochhaus", {"Putz"}, true}}},
        {"Moderne Stadt",
         {{B::Hut, "Moderne Villa", {"Modern"}, true},
          {B::House, "Moderne Villa", {"Modern"}, true},
          {B::Villa, "Moderne Villa", {"Modern"}, false},
          {B::RowHouse, "Moderne", {"Modern"}, true},
          {B::Courtyard, "Moderne", {"Modern"}, true, 1},
          {B::Apartment, "Moderne", {"Modern"}, true, 2},
          {B::Mansion, "Moderne Villa", {"Modern"}, false},
          {B::Commercial, "Moderne", {"Modern"}, true, 2},
          {B::Tower, "Hochhaus", {"Modern"}, true},
          {B::Skyscraper, "Hochhaus", {"Modern"}, true}}},
        {"Bunte Altstadt",
         {{B::Hut, "Wuerfelhaus", {"Bunt", "Putz"}, true},
          {B::House, "Wuerfelhaus", {"Bunt", "Putz"}, true},
          {B::Villa, "Villa", {"Putz"}, false},
          {B::RowHouse, "Wuerfelhaus", {"Bunt", "Putz"}, true},
          {B::Courtyard, "Wuerfelhaus", {"Bunt", "Putz"}, true},
          {B::Apartment, "Wuerfelhaus", {"Bunt", "Putz"}, true},
          {B::Mansion, "Herrenhaus", {"Putz"}, false},
          {B::Commercial, "Wuerfelhaus", {"Bunt", "Putz"}, true},
          {B::Tower, "Hochhaus", {"Putz"}, true},
          {B::Skyscraper, "Hochhaus", {"Putz", "Modern"}, true}},
         true}, // dicht: kleine Würfelhäuser, Gassen
        {"Pariser Boulevard",
         {{B::Hut, "Boulevard", {"Boulevard"}, false},
          {B::House, "Boulevard", {"Boulevard"}, false},
          {B::Villa, "Stuckvilla", {"Boulevard"}, false},
          {B::RowHouse, "Boulevard", {"Boulevard"}, true},
          {B::Courtyard, "Boulevard", {"Boulevard"}, false},
          {B::Apartment, "Boulevard", {"Boulevard"}, true},
          {B::Mansion, "Stuckvilla", {"Boulevard"}, false},
          {B::Commercial, "Boulevard", {"Boulevard"}, true},
          {B::Tower, "Hochhaus", {"Boulevard", "Modern"}, true},
          {B::Skyscraper, "Hochhaus", {"Boulevard", "Modern"}, true}},
         false,
         true}, // Blockrand: Häuser folgen den Straßen, Innenhof
    };
    return cities;
}

LayoutMode layoutModeFor(int cityStyle) {
    const auto& cities = builtinCityStyles();
    if (cityStyle < 0 || cityStyle >= static_cast<int>(cities.size())) {
        return LayoutMode::Normal;
    }
    if (cities[static_cast<size_t>(cityStyle)].perimeter) {
        return LayoutMode::Perimeter;
    }
    return cities[static_cast<size_t>(cityStyle)].dense ? LayoutMode::Dense : LayoutMode::Normal;
}

const TypeLook& lookFor(BuildingType type, int cityStyle) {
    const auto& cities = builtinCityStyles();
    if (cityStyle >= 0 && cityStyle < static_cast<int>(cities.size())) {
        for (const TypeLook& look : cities[static_cast<size_t>(cityStyle)].looks) {
            if (look.type == type) {
                return look;
            }
        }
    }
    return lookFor(type);
}

const HouseStyle* findStyle(const std::string& name) {
    for (const HouseStyle& s : builtinStyles()) {
        if (s.name == name) {
            return &s;
        }
    }
    return &builtinStyles().front();
}

int findPaletteIndex(const std::string& name) {
    const auto& list = builtinPalettes();
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

const TypeLook& lookFor(BuildingType type) {
    for (const TypeLook& look : builtinTypeLooks()) {
        if (look.type == type) {
            return look;
        }
    }
    return builtinTypeLooks().front();
}

int pickPalette(const std::vector<std::string>& families, uint32_t random) {
    const auto& list = builtinPalettes();
    if (families.empty()) {
        return 0;
    }
    // erst Familie, dann Variante darin
    const std::string& family = families[random % families.size()];
    std::vector<int> candidates;
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].family == family) {
            candidates.push_back(static_cast<int>(i));
        }
    }
    if (candidates.empty()) {
        return 0;
    }
    return candidates[(random / 7u) % candidates.size()];
}

} // namespace tt
