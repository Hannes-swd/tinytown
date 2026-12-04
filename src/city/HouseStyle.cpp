#include "city/HouseStyle.h"

#include <cmath>
#include <cstdlib>

namespace tt {

namespace {

const char* kRoleNames[kRoleCount] = {"Wand", "Sockel", "Rahmen", "Glas", "Laden", "Tuer", "Akzent", "Metall",
                                      "Dach", "Schornstein", "Kasten", "Pflanze", "Bluete", "Markise",
                                      "Markise2", "Schild", "Fachwerk", "Stein", "Stamm", "Laub", "Laub2",
                                      "Ranke", "Ranke2", "Leuchte", "Schnee", "Eis"};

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
        .set(Role::Snow, "#e8eef7").set(Role::Ice, "#cfe7f3");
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
        .surface(Role::Blossom, Material::Paint);
    return p;
}

} // namespace

const char* roleName(Role role) { return kRoleNames[static_cast<size_t>(role)]; }

bool isFoliageRole(Role role) {
    return role == Role::Leaf || role == Role::Leaf2 || role == Role::Ivy || role == Role::Ivy2;
}

int pickNaturePalette(uint32_t random) { return pickPalette({"Natur"}, random * 7u); }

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
        list.push_back(tower);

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
