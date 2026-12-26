#include "ui/MainMenu.h"

#include "audio/Audio.h"
#include "game/SaveGame.h"
#include "ui/Icons.h"
#include "ui/Ui.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace tt {

namespace {

// Gleiche Farben wie die Leiste (Ui.cpp): Swapchain ist sRGB, daher linear umrechnen
float lin(float v) { return std::pow(v, 2.2f); }
ImVec4 rgb(float r, float g, float b, float a = 1.0f) { return ImVec4(lin(r), lin(g), lin(b), a); }
const ImVec4 kPaper = rgb(0.985f, 0.98f, 0.975f, 0.96f);
const ImVec4 kPaperDark = rgb(0.93f, 0.925f, 0.915f, 1.0f);
const ImVec4 kHover = rgb(0.90f, 0.895f, 0.885f, 1.0f);
const ImVec4 kInk = rgb(0.20f, 0.21f, 0.25f, 1.0f);
const ImVec4 kMuted = rgb(0.50f, 0.51f, 0.56f, 1.0f);
const ImVec4 kAccent = rgb(0.95f, 0.50f, 0.36f, 1.0f);
const ImVec4 kAccentHover = rgb(0.97f, 0.60f, 0.47f, 1.0f);
const ImVec4 kAccentSoft = rgb(0.99f, 0.89f, 0.84f, 1.0f);

constexpr float kBig = 68.0f;   // Knopf in der Hauptspalte
constexpr float kSmall = 42.0f; // Knopf auf den Seiten

std::vector<SaveInfo> g_saves;

void tip(const char* title, const char* detail) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 9.0f));
    ImGui::BeginTooltip();
    if (ImFont* f = uiBoldFont()) {
        ImGui::PushFont(f);
    }
    ImGui::TextUnformatted(title);
    if (uiBoldFont()) {
        ImGui::PopFont();
    }
    if (detail && detail[0]) {
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 280.0f);
        ImGui::TextUnformatted(detail);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    ImGui::EndTooltip();
    ImGui::PopStyleVar();
}

bool button(const char* id, Icon icon, bool on, float size, const char* title, const char* detail = nullptr,
            bool enabled = true) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size)) && enabled;
    const bool hov = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size, p.y + size);
    const float round = size * 0.3f;
    if (on) {
        d->AddRectFilled(p, q, ImGui::GetColorU32(hov ? kAccentHover : kAccent), round);
    } else if (held && enabled) {
        d->AddRectFilled(p, q, ImGui::GetColorU32(kHover), round);
    } else if (hov && enabled) {
        d->AddRectFilled(p, q, ImGui::GetColorU32(kAccentSoft), round);
    } else {
        d->AddRectFilled(p, q, ImGui::GetColorU32(kPaperDark), round);
    }
    const ImU32 fg = ImGui::GetColorU32(!enabled ? rgb(0.75f, 0.75f, 0.78f) : on ? rgb(1, 1, 1) : kInk);
    drawIcon(d, icon, ImVec2(p.x + size * 0.5f, p.y + size * 0.5f), size * 0.5f, fg);
    if (title && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        tip(title, detail);
    }
    if (pressed) {
        playSfx(Sfx::Click);
    }
    return pressed;
}

// Zeile: Symbol (mit Tooltip) + Regler
bool sliderRow(const char* id, Icon icon, const char* title, const char* detail, float& v, float lo, float hi,
               const char* fmt, float width) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(34.0f, 34.0f));
    drawIcon(ImGui::GetWindowDrawList(), icon, ImVec2(p.x + 17.0f, p.y + 17.0f), 15.0f, ImGui::GetColorU32(kInk));
    if (ImGui::IsItemHovered()) {
        tip(title, detail);
    }
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
    ImGui::SetNextItemWidth(width);
    const float before = v;
    ImGui::SliderFloat(id, &v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
        tip(title, detail);
    }
    return v != before;
}

void refreshSaves() { g_saves = listSaves(); }

const SaveInfo* continueSave(const Settings& s) {
    // g_saves ist nach Zeit sortiert: der neuere von Spielstand und "(Auto)" gewinnt
    for (const SaveInfo& i : g_saves) {
        if (i.valid && !s.lastSave.empty() && (i.name == s.lastSave || i.name == autoSaveName(s.lastSave))) {
            return &i;
        }
    }
    for (const SaveInfo& i : g_saves) { // sonst der neueste
        if (i.valid) {
            return &i;
        }
    }
    return nullptr;
}

} // namespace

void MainMenu::open(Mode m) {
    m_mode = m;
    m_page = Page::Root;
    m_confirm = Confirm::None;
    m_openTime = ImGui::GetTime();
    refreshSaves();
    playSfx(Sfx::Open, 0.8f);
}

void MainMenu::showPage(int page) {
    m_page = page == 1 ? Page::NewCity : page == 2 ? Page::Load : page >= 3 ? Page::Settings : Page::Root;
    m_settingsTab = std::clamp(page - 3, 0, 2);
    refreshSaves();
}

MainMenu::Action MainMenu::draw(SDL_Window* window, Settings& settings, bool& settingsChanged, const std::string& nowPlaying,
                                bool& skipSong) {
    Action act;
    if (m_mode == Mode::Hidden) {
        return act;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const float W = io.DisplaySize.x;
    const float H = io.DisplaySize.y;
    const bool pause = m_mode == Mode::Pause;
    const float appear = std::clamp(static_cast<float>(ImGui::GetTime() - m_openTime) / 0.35f, 0.0f, 1.0f);

    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    if (pause) { // Spiel abdunkeln
        bg->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(20, 22, 30, static_cast<int>(110 * appear)));
    } else { // links sanfter Verlauf, damit Titel und Knöpfe lesbar sind
        bg->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W * 0.45f, H), IM_COL32(15, 18, 28, 120), IM_COL32(15, 18, 28, 0),
                                    IM_COL32(15, 18, 28, 0), IM_COL32(15, 18, 28, 120));
    }

    // Titel
    {
        ImFont* f = uiTitleFont() ? uiTitleFont() : ImGui::GetFont();
        const float size = 76.0f;
        const ImVec2 pos(56.0f, H * 0.14f - 20.0f * (1.0f - appear));
        const char* title = pause ? "Pause" : "TinyTown";
        bg->AddText(f, size, ImVec2(pos.x + 2.0f, pos.y + 3.0f), IM_COL32(0, 0, 0, static_cast<int>(90 * appear)), title);
        bg->AddText(f, size, pos, IM_COL32(255, 255, 255, static_cast<int>(255 * appear)), title);
    }

    // Hauptspalte
    const float colX = 56.0f;
    const float colY = H * 0.14f + 110.0f;
    ImGui::SetNextWindowPos(ImVec2(colX, colY));
    ImGui::SetNextWindowBgAlpha(0.92f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 12.0f));
    ImGui::Begin("##menucol", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    const SaveInfo* cont = continueSave(settings);
    if (pause) {
        if (button("##resume", Icon::Play, false, kBig, "Weiterspielen", "Zurück ins Spiel (Esc)")) {
            act.kind = Action::Kind::Resume;
        }
        if (button("##save", Icon::Save, false, kBig, "Speichern", "Spielstand-Fenster öffnen (Strg+S speichert sofort)")) {
            act.kind = Action::Kind::OpenSaves;
        }
    } else {
        std::string detail = cont ? "Zuletzt: " + cont->name + "  (" + formatSaveTime(cont->time) + ")" : "Noch kein Spielstand";
        if (button("##continue", Icon::Play, false, kBig, "Weiterspielen", detail.c_str(), cont != nullptr) && cont) {
            act.kind = Action::Kind::Continue;
            act.name = cont->name;
        }
        if (button("##new", Icon::NewCity, m_page == Page::NewCity, kBig, "Neue Stadt",
                   "Leere Landschaft, mit Startbudget oder als Sandkasten")) {
            m_page = m_page == Page::NewCity ? Page::Root : Page::NewCity;
        }
    }
    if (button("##load", Icon::Load, m_page == Page::Load, kBig, "Laden", "Gespeicherte Stadt laden")) {
        m_page = m_page == Page::Load ? Page::Root : Page::Load;
        refreshSaves();
    }
    if (button("##settings", Icon::Gear, m_page == Page::Settings, kBig, "Einstellungen", "Ton, Grafik und Tasten")) {
        m_page = m_page == Page::Settings ? Page::Root : Page::Settings;
    }
    if (pause) {
        if (button("##home", Icon::Home, m_confirm == Confirm::ToMainMenu, kBig, "Hauptmenü",
                   "Zurück zum Startbildschirm. Die Stadt wird vorher automatisch gesichert")) {
            m_confirm = m_confirm == Confirm::ToMainMenu ? Confirm::None : Confirm::ToMainMenu;
            m_page = Page::Root;
        }
    }
    if (button("##quit", Icon::Power, m_confirm == Confirm::Quit, kBig, "Beenden",
               pause ? "Spiel beenden. Die Stadt wird vorher automatisch gesichert" : "Spiel beenden")) {
        if (pause) {
            m_confirm = m_confirm == Confirm::Quit ? Confirm::None : Confirm::Quit;
            m_page = Page::Root;
        } else {
            act.kind = Action::Kind::Quit;
        }
    }
    const ImVec2 colPos = ImGui::GetWindowPos();
    const ImVec2 colSize = ImGui::GetWindowSize();
    ImGui::End();
    ImGui::PopStyleVar(2);

    // Seite rechts neben der Spalte
    const ImVec2 pagePos(colPos.x + colSize.x + 16.0f, colPos.y);
    const ImGuiWindowFlags pageFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    if (m_confirm != Confirm::None) {
        ImGui::SetNextWindowPos(pagePos);
        ImGui::Begin("##menuconfirm", nullptr, pageFlags);
        const bool quit = m_confirm == Confirm::Quit;
        ImGui::TextUnformatted(quit ? "Spiel beenden?" : "Zurück zum Hauptmenü?");
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::TextUnformatted("Nicht Gespeichertes geht verloren.");
        ImGui::PopStyleColor();
        if (button("##confyes", Icon::Check, true, kSmall, quit ? "Ja, beenden" : "Ja, zum Hauptmenü")) {
            act.kind = quit ? Action::Kind::Quit : Action::Kind::ToMainMenu;
            m_confirm = Confirm::None;
        }
        ImGui::SameLine();
        if (button("##confsave", Icon::Save, false, kSmall, "Erst speichern", "Spielstand-Fenster öffnen")) {
            act.kind = Action::Kind::OpenSaves;
            m_confirm = Confirm::None;
        }
        ImGui::SameLine();
        if (button("##confno", Icon::Close, false, kSmall, "Abbrechen")) {
            m_confirm = Confirm::None;
        }
        ImGui::End();
    } else if (m_page == Page::NewCity) {
        ImGui::SetNextWindowPos(pagePos);
        ImGui::Begin("##menunew", nullptr, pageFlags);
        // Zwei Möglichkeiten zur Auswahl (wie Radio-Knöpfe), darunter "Los geht's"
        const auto option = [&](const char* id, Icon icon, bool on, const char* title, const char* sub) {
            const float rowY = ImGui::GetCursorPosY();
            const bool clicked = button(id, icon, on, kSmall, title, sub);
            ImGui::SameLine(0.0f, 14.0f);
            ImGui::BeginGroup();
            const float textH = ImGui::GetTextLineHeight() * 2.0f + 2.0f;
            const float rowH = std::max(kSmall, textH);
            ImGui::SetCursorPosY(rowY + (rowH - textH) * 0.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 2.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, on ? kInk : kMuted);
            ImGui::TextUnformatted(title);
            ImGui::PopStyleColor();
            ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
            ImGui::TextUnformatted(sub);
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
            ImGui::EndGroup();
            ImGui::SetCursorPosY(rowY + rowH + 10.0f);
            return clicked;
        };
        if (option("##budget", Icon::Coin, !m_sandbox, "Mit Startbudget", "50.000 \xe2\x82\xac, am Anfang ist Bauen halb so teuer")) {
            m_sandbox = false;
        }
        if (option("##sandbox", Icon::NewCity, m_sandbox, "Sandkasten", "Unbegrenztes Geld, alles gratis")) {
            m_sandbox = true;
        }
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        if (option("##newgo", Icon::Check, true, "Stadt gr\xc3\xbcnden", "Leere Winterlandschaft")) {
            act.kind = Action::Kind::NewCity;
            act.sandbox = m_sandbox;
        }
        ImGui::End();
    } else if (m_page == Page::Load) {
        ImGui::SetNextWindowPos(pagePos);
        ImGui::SetNextWindowSizeConstraints(ImVec2(360.0f, 0.0f), ImVec2(460.0f, H * 0.6f));
        ImGui::Begin("##menuload", nullptr, pageFlags);
        if (g_saves.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
            ImGui::TextUnformatted("Noch keine Spielstände");
            ImGui::PopStyleColor();
        }
        int n = 0;
        for (const SaveInfo& s : g_saves) {
            ImGui::PushID(n++);
            const ImVec2 rowStart = ImGui::GetCursorPos();
            const char* detail = s.valid ? nullptr : "Spielstand passt nicht zu dieser Version";
            if (button("##l", Icon::Load, false, kSmall, s.valid ? "Laden" : "Nicht lesbar", detail, s.valid)) {
                act.kind = Action::Kind::Load;
                act.name = s.name;
            }
            ImGui::SameLine(0.0f, 12.0f);
            ImGui::SetCursorPosY(rowStart.y + 1.0f);
            ImGui::BeginGroup();
            ImGui::TextUnformatted(s.name.c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
            ImGui::Text("%s  \xc2\xb7  %u Grundstücke, %u Straßen", formatSaveTime(s.time).c_str(), s.lots, s.roads);
            ImGui::PopStyleColor();
            ImGui::EndGroup();
            ImGui::PopID();
        }
        ImGui::End();
    } else if (m_page == Page::Settings) {
        ImGui::SetNextWindowPos(pagePos);
        ImGui::Begin("##menusettings", nullptr, pageFlags);
        drawSettings(window, settings, settingsChanged);
        ImGui::End();
    }

    // Musik unten rechts: Titel + nächstes Stück
    {
        ImGui::SetNextWindowPos(ImVec2(W - 24.0f, H - 24.0f), 0, ImVec2(1.0f, 1.0f));
        ImGui::SetNextWindowBgAlpha(0.85f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 8.0f));
        ImGui::Begin("##menumusic", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(26.0f, 32.0f));
        drawIcon(ImGui::GetWindowDrawList(), Icon::Music, ImVec2(p.x + 13.0f, p.y + 16.0f), 11.0f, ImGui::GetColorU32(kInk));
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (32.0f - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::PushStyleColor(ImGuiCol_Text, nowPlaying.empty() ? kMuted : kInk);
        ImGui::TextUnformatted(nowPlaying.empty() ? "\xe2\x80\x93" : nowPlaying.c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4.0f);
        if (button("##skip", Icon::SkipSong, false, 32.0f, "Nächstes Stück", "Musik aus der MusicEngine")) {
            skipSong = true;
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }
    return act;
}

void MainMenu::drawSettings(SDL_Window* window, Settings& s, bool& changed) {
    // Reiter: Ton | Grafik | Tasten
    if (button("##tabsound", Icon::Speaker, m_settingsTab == 0, kSmall, "Ton", "Lautstärke von Musik, Effekten und Umgebung")) {
        m_settingsTab = 0;
    }
    ImGui::SameLine();
    if (button("##tabgfx", Icon::Monitor, m_settingsTab == 1, kSmall, "Grafik", "Schatten, Sichtweite, Auflösung, VSync, Größe der Oberfläche")) {
        m_settingsTab = 1;
    }
    ImGui::SameLine();
    if (button("##tabkeys", Icon::Keyboard, m_settingsTab == 2, kSmall, "Tasten", "Übersicht der Tastenkürzel")) {
        m_settingsTab = 2;
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    const float sw = 300.0f;

    if (m_settingsTab == 0) {
        float m = s.master * 100.0f, mu = s.music * 100.0f, fx = s.sfx * 100.0f, am = s.ambience * 100.0f;
        if (sliderRow("##vmaster", Icon::Speaker, "Gesamt", "Lautstärke von allem", m, 0, 100, "%.0f %%", sw)) {
            s.master = m / 100.0f;
            changed = true;
        }
        if (sliderRow("##vmusic", Icon::Music, "Musik", "Ruhige Winterstücke aus der MusicEngine", mu, 0, 100, "%.0f %%", sw)) {
            s.music = mu / 100.0f;
            changed = true;
        }
        if (sliderRow("##vsfx", Icon::Bolt, "Effekte", "Klicks, Bauen, Abriss, Glocken", fx, 0, 100, "%.0f %%", sw)) {
            s.sfx = fx / 100.0f;
            changed = true;
            if (!ImGui::IsMouseDown(0)) {
                playSfx(Sfx::Click);
            }
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            playSfx(Sfx::Build, 0.8f); // Probe in neuer Lautstärke
        }
        if (sliderRow("##vamb", Icon::Ambience, "Umgebung", "Wind, Verkehr, Schritte, Martinshorn, Bahnübergang", am, 0, 100,
                      "%.0f %%", sw)) {
            s.ambience = am / 100.0f;
            changed = true;
        }
    } else if (m_settingsTab == 1) {
        // Schatten: vier Stufen als Symbol-Knöpfe
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(34.0f, 34.0f));
            drawIcon(ImGui::GetWindowDrawList(), Icon::Shadow, ImVec2(p.x + 17.0f, p.y + 17.0f), 15.0f, ImGui::GetColorU32(kInk));
            if (ImGui::IsItemHovered()) {
                tip("Schatten", "Aus, weich (weiter Bereich), normal, scharf (kleiner Bereich)");
            }
            static const char* names[] = {"Schatten aus", "Schatten weich", "Schatten normal", "Schatten scharf"};
            static const char* details[] = {"Keine Schatten (schneller)", "Weiter Bereich, weichere Kanten",
                                            "Ausgewogen", "Kleinerer Bereich, schärfere Kanten"};
            static const Icon icons[] = {Icon::Close, Icon::Sun, Icon::Shadow, Icon::Check};
            for (int i = 0; i < 4; ++i) {
                ImGui::SameLine(0.0f, i == 0 ? 12.0f : 6.0f);
                ImGui::PushID(i);
                if (button("##sh", icons[i], s.shadows == i, 34.0f, names[i], details[i])) {
                    s.shadows = i;
                    changed = true;
                }
                ImGui::PopID();
            }
        }
        float vd = s.viewDistance * 100.0f;
        if (sliderRow("##view", Icon::Eye, "Sichtweite", "Wie weit Landschaft und Dunst reichen", vd, 50, 160, "%.0f %%", sw)) {
            s.viewDistance = vd / 100.0f;
            changed = true;
        }
        float ui = s.uiScale * 100.0f;
        if (sliderRow("##uiscale", Icon::TextSize, "Größe der Oberfläche", "Menüs, Symbole und Schrift", ui, 75, 160, "%.0f %%", sw)) {
            s.uiScale = std::round(ui / 5.0f) * 0.05f;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            changed = true; // erst beim Loslassen anwenden (Schrift wird neu gebaut)
        }
        // Auflösung
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(34.0f, 34.0f));
            drawIcon(ImGui::GetWindowDrawList(), Icon::Monitor, ImVec2(p.x + 17.0f, p.y + 17.0f), 15.0f, ImGui::GetColorU32(kInk));
            if (ImGui::IsItemHovered()) {
                tip("Auflösung", s.fullscreen ? "Bildschirm-Auflösung im Vollbild" : "Fenstergröße");
            }
            ImGui::SameLine(0.0f, 12.0f);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
            ImGui::SetNextItemWidth(sw - 92.0f);
            char cur[48];
            std::snprintf(cur, sizeof(cur), "%d \xc3\x97 %d", s.width, s.height);
            if (ImGui::BeginCombo("##res", cur)) {
                std::set<std::pair<int, int>> sizes;
                const SDL_DisplayID display = SDL_GetDisplayForWindow(window);
                int count = 0;
                if (SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(display, &count)) {
                    for (int i = 0; i < count; ++i) {
                        if (modes[i]->w >= 1024 && modes[i]->h >= 600) {
                            sizes.insert({modes[i]->w, modes[i]->h});
                        }
                    }
                    SDL_free(modes);
                }
                if (sizes.empty()) {
                    for (auto wh : {std::pair{1280, 720}, std::pair{1600, 900}, std::pair{1920, 1080}, std::pair{2560, 1440}}) {
                        sizes.insert(wh);
                    }
                }
                for (auto it = sizes.rbegin(); it != sizes.rend(); ++it) {
                    char b[48];
                    std::snprintf(b, sizeof(b), "%d \xc3\x97 %d", it->first, it->second);
                    if (ImGui::Selectable(b, it->first == s.width && it->second == s.height)) {
                        s.width = it->first;
                        s.height = it->second;
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4.0f);
            if (button("##full", Icon::Fullscreen, s.fullscreen, 36.0f, s.fullscreen ? "Vollbild: an" : "Vollbild: aus",
                       "Umschalten zwischen Fenster und Vollbild")) {
                s.fullscreen = !s.fullscreen;
                changed = true;
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (button("##vsync", Icon::VSync, s.vsync, 36.0f, s.vsync ? "VSync: an" : "VSync: aus",
                       "An: Bildrate folgt dem Bildschirm (kein Zerreißen, weniger Strom)")) {
                s.vsync = !s.vsync;
                changed = true;
            }
        }
    } else {
        // Tastenübersicht
        static const char* keys[][2] = {
            {"Rechte Maustaste ziehen", "Kamera drehen"},
            {"Mittlere Maustaste ziehen", "Kamera verschieben"},
            {"Mausrad", "Zoomen"},
            {"Linke Maustaste", "Bauen, Auswählen"},
            {"Esc", "Abbrechen / Pause-Menü"},
            {"Leertaste", "Spiel anhalten / weiter"},
            {"Strg + S", "Schnell speichern"},
            {"K", "Kurve / Ecke beim Zeichnen"},
            {"Strg (beim Zeichnen)", "Nächster Punkt andersherum"},
            {"Shift (beim Zeichnen)", "Scharfe Ecke"},
            {"G", "Zu Fuß durch die Stadt"},
            {"W A S D + Maus", "Zu Fuß: gehen und schauen"},
            {"Shift / Leertaste", "Zu Fuß: rennen / springen"},
            {"L", "Zu Fuß: Taschenlampe"},
            {"T", "Stil-Shader an/aus"},
        };
        if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
            for (const auto& k : keys) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                if (ImFont* f = uiBoldFont()) {
                    ImGui::PushFont(f);
                }
                ImGui::TextUnformatted(k[0]);
                if (uiBoldFont()) {
                    ImGui::PopFont();
                }
                ImGui::TableSetColumnIndex(1);
                ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
                ImGui::TextUnformatted(k[1]);
                ImGui::PopStyleColor();
            }
            ImGui::EndTable();
        }
    }
}

} // namespace tt
