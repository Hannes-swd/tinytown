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
    Save, Load, NewCity, Check,
    // Straßen- und Kreuzungsfenster
    Lanes1, Lanes2, Lanes3, OneWay, Reverse, RuleRight, RulePriority, RuleLight, RuleStop, Movements,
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
    // Versorgung (Strom, Wasser, Müll)
    Utility, PowerCoal, PowerWind, PowerSolar, WaterTower, Recycle, PowerLine, WaterPipe, Overlay, Bolt, Drop,
    // Stadtwerte (Einwohner, Geld, Zufriedenheit, Karten)
    Smile, Frown, People, Coin, Noise, Leisure, Clean, Map, Work, Van, Chart,
    // Parks und Plätze, Stadtteile und ihre Regeln
    Park, Square, Fountain, Monument, District, Speed30, NoThrough, NoSmoking, NightQuiet, Claim,
    // Ego-Modus (zu Fuß durch die Stadt)
    Walk, Car, SteeringWheel, CarDoor, Mouse,
    // Nahverkehr
    Bus, BusStop, BusLine, BusDepot, Tram, Rails, Train,
    // Hauptgruppen der Leiste
    GroupTransport, GroupBuild, GroupLand, GroupPlan,
    // Pflegeheim und Friedhof (eigene Symbole statt Krankenhaus/Kirche)
    NursingHome, Cemetery,
    // Wetter
    WeatherCloud, WeatherFog, WeatherStorm,
    // Hauptmenü und Einstellungen
    Gear, Power, Home, Music, Speaker, Ambience, Shadow, Eye, Monitor, Fullscreen, VSync, TextSize, Keyboard, Back,
    SkipSong,
    // Bürger-Meldungen (Sprechblase) und Warnung (Dreieck)
    Speech, Warning,
    // Nachbarstädte und Handel
    Signpost, Trade,
};

// Symbol in ein Quadrat der Kantenlänge size um center zeichnen
void drawIcon(ImDrawList* draw, Icon icon, ImVec2 center, float size, ImU32 color);

} // namespace tt
