#pragma once

#include "game/Settings.h"

#include <string>
#include <vector>

struct SDL_Window;

namespace tt {

// Startbildschirm und Pause-Menü (Esc im Spiel), nur Symbole mit Tooltips.
// Seiten: Neue Stadt (Sandkasten), Laden, Einstellungen (Ton, Grafik, Tasten).
class MainMenu {
public:
    enum class Mode { Hidden, Main, Pause };
    struct Action {
        enum class Kind { None, Continue, Resume, NewCity, Load, OpenSaves, ToMainMenu, Quit };
        Kind kind = Kind::None;
        std::string name;     // Load / Continue: Spielstand
        bool sandbox = false; // NewCity
    };

    void open(Mode m);
    void close() { m_mode = Mode::Hidden; m_page = Page::Root; m_confirm = Confirm::None; }
    Mode mode() const { return m_mode; }
    bool active() const { return m_mode != Mode::Hidden; }
    // Test: Seite vorwählen (0 Hauptseite, 1 Neue Stadt, 2 Laden, 3 Ton, 4 Grafik, 5 Tasten)
    void showPage(int page);

    // Zeichnen (zwischen Ui::beginFrame und endFrame). settingsChanged: Werte wurden verändert
    // (main wendet sie an und speichert); nowPlaying: aktuelles Musikstück.
    Action draw(SDL_Window* window, Settings& settings, bool& settingsChanged, const std::string& nowPlaying,
                bool& skipSong);

private:
    enum class Page { Root, NewCity, Load, Settings };
    enum class Confirm { None, ToMainMenu, Quit };
    void drawSettings(SDL_Window* window, Settings& s, bool& changed);
    Mode m_mode = Mode::Hidden;
    Page m_page = Page::Root;
    Confirm m_confirm = Confirm::None;
    int m_settingsTab = 0; // 0 Ton, 1 Grafik, 2 Tasten
    bool m_sandbox = false;
    double m_openTime = 0.0;
};

} // namespace tt
