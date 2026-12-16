#include "game/Settings.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>

namespace tt {

std::string settingsPath() {
    std::string dir;
    if (char* pref = SDL_GetPrefPath("TinyTown", "TinyTown")) {
        dir = pref;
        SDL_free(pref);
    }
    return dir + "einstellungen.ini";
}

Settings loadSettings() {
    Settings s;
    std::ifstream in(std::filesystem::u8path(settingsPath()));
    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) {
            continue;
        }
        auto trim = [](std::string t) {
            const size_t a = t.find_first_not_of(" \t");
            const size_t b = t.find_last_not_of(" \t");
            return a == std::string::npos ? std::string() : t.substr(a, b - a + 1);
        };
        kv[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    auto num = [&](const char* key, float def, float lo, float hi) {
        const auto it = kv.find(key);
        if (it == kv.end()) {
            return def;
        }
        try {
            return std::clamp(std::stof(it->second), lo, hi);
        } catch (...) {
            return def;
        }
    };
    s.master = num("lautstaerke_gesamt", s.master, 0, 1);
    s.music = num("lautstaerke_musik", s.music, 0, 1);
    s.sfx = num("lautstaerke_effekte", s.sfx, 0, 1);
    s.ambience = num("lautstaerke_umgebung", s.ambience, 0, 1);
    s.shadows = static_cast<int>(num("schatten", static_cast<float>(s.shadows), 0, 3));
    s.viewDistance = num("sichtweite", s.viewDistance, 0.5f, 1.6f);
    s.fullscreen = num("vollbild", s.fullscreen ? 1.0f : 0.0f, 0, 1) > 0.5f;
    s.width = static_cast<int>(num("breite", static_cast<float>(s.width), 640, 7680));
    s.height = static_cast<int>(num("hoehe", static_cast<float>(s.height), 480, 4320));
    s.vsync = num("vsync", s.vsync ? 1.0f : 0.0f, 0, 1) > 0.5f;
    s.uiScale = num("ui_groesse", s.uiScale, 0.75f, 1.6f);
    if (const auto it = kv.find("letzter_spielstand"); it != kv.end()) {
        s.lastSave = it->second;
    }
    return s;
}

bool saveSettings(const Settings& s) {
    std::ofstream out(std::filesystem::u8path(settingsPath()));
    if (!out) {
        return false;
    }
    out << "# TinyTown Einstellungen (wird vom Spiel geschrieben)\n";
    out << "lautstaerke_gesamt = " << s.master << "\n";
    out << "lautstaerke_musik = " << s.music << "\n";
    out << "lautstaerke_effekte = " << s.sfx << "\n";
    out << "lautstaerke_umgebung = " << s.ambience << "\n";
    out << "# Schatten: 0 aus, 1 weich, 2 normal, 3 scharf\n";
    out << "schatten = " << s.shadows << "\n";
    out << "sichtweite = " << s.viewDistance << "\n";
    out << "vollbild = " << (s.fullscreen ? 1 : 0) << "\n";
    out << "breite = " << s.width << "\n";
    out << "hoehe = " << s.height << "\n";
    out << "vsync = " << (s.vsync ? 1 : 0) << "\n";
    out << "ui_groesse = " << s.uiScale << "\n";
    out << "letzter_spielstand = " << s.lastSave << "\n";
    return true;
}

} // namespace tt
