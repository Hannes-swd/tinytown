#pragma once

#include <string>

namespace tt {

// Einstellungen des Spielers, gespeichert als Textdatei
// %APPDATA%\TinyTown\TinyTown\einstellungen.ini (Zeilen "schluessel = wert")
struct Settings {
    // Lautstärken 0..1
    float master = 0.8f;
    float music = 0.55f;
    float sfx = 0.8f;
    float ambience = 0.7f;
    // Grafik
    int shadows = 2;           // 0 aus, 1 weich (weiter Bereich), 2 normal, 3 scharf (kleiner Bereich)
    float viewDistance = 1.0f; // Faktor auf die Sichtweite, 0.5 .. 1.6
    bool fullscreen = false;
    int width = 1280;          // Fenstergröße bzw. Auflösung im Vollbild
    int height = 720;
    bool vsync = true;
    float uiScale = 1.0f;      // Größe der Oberfläche, 0.75 .. 1.6
    // Zuletzt gespielter Spielstand (für "Weiterspielen")
    std::string lastSave;
};

std::string settingsPath();
Settings loadSettings();
bool saveSettings(const Settings& s);

} // namespace tt
