#pragma once

#include <imgui.h>

namespace tt {

// Selbst gezeichnete Linien-Symbole für die Oberfläche (keine Schrift, keine Bilder).
enum class Icon {
    // Kategorien der Leiste
    Select, Road, House, Civic, Tree, Mountain, Water, Demolish, View,
    // Transport
    Alley, Street, Avenue, StreetWalk, AvenueWalk, Footpath, CurveMode, CornerMode, Plaza, Roundabout, StarPlaza,
    // Gebäude
    Lot, Grow, Palette,
    // Öffentlich
    Fire, Hospital, School, Police, TownHall, Church, Library, Museum,
    // Natur
    TreeRound, TreeOak, Poplar, Conifer, Fir, Bush, BerryBush, Lamp,
    // Gelände
    Raise, Lower, BrushSmall, BrushMedium, BrushLarge,
    // Wasser
    Creek, River, Stream, Fill,
    // Ansicht
    Dream, Realistic, Sun, Moon, Play, Pause, Fast, Snow, Help,
    // Spielstände
    Save,
    // Hausfenster
    Close, Form, Window, Deco, Roof, Upgrade, Floors, Height, Area, Up, Down,
    // Hausfenster-Seiten: allgemeine Aktionen
    Plus, Minus, NewBlock, Attach, Cut, Trash, Reset, Split,
    // Fenster
    WinTall, WinSmall, WinArch, Door, Shutters, Flowerbox, Balcony,
    // Deko
    Brush, IvyGrow, Icicles, Eraser,
    // Dach
    Auto, RoofGable, RoofHip, RoofMansard, RoofFlat, RoofStepped, RidgeAlong, RidgeAcross, Dormer, Chimney, Skylight,
};

// Symbol in ein Quadrat der Kantenlänge size um center zeichnen
void drawIcon(ImDrawList* draw, Icon icon, ImVec2 center, float size, ImU32 color);

} // namespace tt
