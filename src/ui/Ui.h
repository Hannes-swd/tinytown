#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>
#include <algorithm>
#include <string>
#include <functional>
#include <glm/glm.hpp>

struct SDL_Window;
union SDL_Event;
struct ImDrawData;
struct ImFont;

namespace tt {

class VulkanContext;
class BuildTools;
class LotCollection;
class Emergency;
class Utilities;
class RoadNetwork;
class CityStats;
class Districts;
class Trade;
class Transit;
class Railway;
enum class StatMap : uint8_t;
struct TimeOfDay;
struct Camera;

// Schriften der Oberfläche (halbfett für Überschriften, groß für den Titel im Hauptmenü)
ImFont* uiBoldFont();
ImFont* uiTitleFont();

// Benutzeroberfläche mit Dear ImGui. Vorerst: provisorische Menüleiste unten
// mit Tabs (Transport, Gebäude, Natur, Abreißen, Ansicht).
class Ui {
public:
    static void debugOpenDrop(int which); // Test: Auswahlliste im Straßenmenü offen zeigen (1 Spuren, 2 Tempo)
    Ui(SDL_Window* window, VulkanContext& ctx, VkFormat depthFormat);
    ~Ui();

    Ui(const Ui&) = delete;
    Ui& operator=(const Ui&) = delete;

    // Leitet das Ereignis an ImGui weiter. true = die Oberfläche benutzt es (Maus über dem Menü),
    // dann soll die Spielwelt es ignorieren.
    bool processEvent(const SDL_Event& event);

    // Maus steht gerade über der Oberfläche
    bool wantsMouse() const;

    void beginFrame();
    // Größe der Oberfläche (Einstellungen), 0.75 .. 1.6; wirkt ab dem nächsten beginFrame
    void setUiScale(float scale);
    // autoGrow: Häuser stocken mit der Zeit von selbst auf
    // weatherMode: -1 = Wetter wechselt von selbst, 0..3 = feste Wetterlage (WeatherKind); weatherNow: aktuelle Lage
    void buildMenu(BuildTools& tools, LotCollection& lots, bool& dreamStyle, TimeOfDay& time, bool& autoGrow,
                   int& weatherMode, int weatherNow);
    // Symbole auf freien Garten-Bauplätzen (nur beim Auswählen); Klick öffnet die Auswahl
    void buildGardenMarkers(BuildTools& tools, LotCollection& lots, const Camera& camera, float windowW, float windowH);
    // Beim Grundstückzeichnen: Symbole auf den Garten-Bauplätzen der Vorschau
    void drawPreviewSlots(const BuildTools& tools, const Camera& camera, float windowW, float windowH);
    // Garten-Auswahl öffnen (für Tests ohne Mausklick)
    void openGarden(uint32_t lot, uint32_t slot) { m_gardenLot = lot; m_gardenSlot = slot; }
    // Werkzeugreihe einer Kategorie aufklappen (Screenshots): 0 Straßen, 1 Wohnhäuser, 2 Öffentlich,
    // 3 Natur, 4 Gelände, 5 Wasser, 6 Abreißen, 7 Ansicht
    void openCategory(int index);
    // Blickrichtung der Kamera am Boden (für die Skizze der Kreuzung im Kreuzungsfenster)
    void setViewForward(float x, float z) { m_viewX = x; m_viewZ = z; }
    // Einsätze: Symbole über den Einsatzorten, Reichweite der ausgewählten Wache, Ruinen im Hausfenster
    void setEmergency(const Emergency* emergency) { m_emergency = emergency; }
    void drawEmergencies(const BuildTools& tools, const LotCollection& lots, const Camera& camera, float windowW,
                         float windowH);
    // Versorgung: Symbole über unversorgten Häusern, Versorgungs-Ansicht (Leitungen eingefärbt),
    // Umkreis des ausgewählten Müllhofs
    void setUtilities(const Utilities* utilities) { m_utilities = utilities; }
    void setTransit(Transit* transit) { m_transit = transit; }
    void setRailway(Railway* railway) { m_railway = railway; }
    void drawUtilities(const BuildTools& tools, const RoadNetwork& roads, const Camera& camera, float windowW,
                       float windowH);
    bool utilityView() const { return m_utilityView; }
    void setUtilityView(bool on) { m_utilityView = on; }
    // Stadtwerte: Anzeige oben (Einwohner, Geld, Zufriedenheit), Legende der Karte, Gesichter über Häusern
    void setCityStats(CityStats* stats); // Haushaltsfenster ändert Steuersätze und Kredite
    // Kosten der laufenden Planung (Straße, Grundstück ...), am Mauszeiger angezeigt
    // Spieltempo: 0 = Pause, 1x / 2x / 3x (wirkt auf alles: Wachsen, Geld, Verkehr, Uhr)
    float gameSpeed() const { return static_cast<float>(m_gameSpeed); }
    void setGameSpeed(int s) {
        if (s == 0 && m_gameSpeed > 0) {
            m_speedBeforePause = m_gameSpeed;
        }
        m_gameSpeed = std::clamp(s, 0, 3);
    }
    void openPanels(bool budget, bool history) { m_budgetOpen = budget; m_historyOpen = history; } // Test
    void openNotes(bool open) { m_notesOpen = open; } // Test
    // Nachbarstädte und Handel (Anschluss-Schilder, Handelsfenster)
    void setTrade(const Trade* trade) { m_trade = trade; }
    void openTrade(bool open) { m_tradeOpen = open; } // Test
    // Klick auf eine Bürger-Meldung: dorthin schauen (einmal abholen)
    bool takeJump(glm::vec3& to) {
        if (!m_hasJump) {
            return false;
        }
        to = m_jump;
        m_hasJump = false;
        return true;
    }
    void togglePause() { setGameSpeed(m_gameSpeed == 0 ? m_speedBeforePause : 0); }
    void setPlanCost(double cost, bool tooExpensive) {
        m_planCost = cost;
        m_planTooExpensive = tooExpensive;
    }
    void drawCityStats(const Camera& camera, float windowW, float windowH);
    // Stadtteile: Rand und großer Name beim Rauszoomen (bzw. im Stadtteil-Werkzeug), Namen anklicken = auswählen;
    // Fenster des ausgewählten Stadtteils (Name, Regeln, Überlappung zuordnen, löschen).
    // ground: Bodenhöhe an einer Stelle; viewDistance: Abstand der Kamera
    void drawDistricts(BuildTools& tools, Districts& districts, const Camera& camera, float windowW, float windowH,
                       float viewDistance, const std::function<float(glm::vec2)>& ground);
    StatMap statMap() const { return m_statMap; }
    void setStatMap(StatMap m) { m_statMap = m; }
    ImDrawData* endFrame();

    // Spielstände: das Fenster stellt Anfragen, main führt sie aus und meldet das Ergebnis
    struct SaveRequest {
        enum class Kind { None, Save, Load, Delete, NewCity };
        Kind kind = Kind::None;
        std::string name;
        bool sandbox = false; // NewCity: Sandkasten (unbegrenztes Geld)
    };
    SaveRequest takeSaveRequest();
    void setSaveResult(const std::string& text, bool error);
    void setCurrentSave(const std::string& name);
    const std::string& currentSave() const { return m_currentSave; }
    void openSaves() { m_savesOpen = true; }
    // Strg+S: unter dem aktuellen Namen speichern, ohne Namen das Fenster öffnen
    void quickSave();
    // Test: Seite des Hausfensters vorwählen (0 Form, 1 Fenster, 2 Deko, 3 Dach, 4 Ausbau)
    void requestHousePage(int page) { m_housePageRequest = page; }
    // Ego-Modus: Knopf "Zu Fuß" wurde gedrückt (einmal abholen)
    bool takeWalkRequest() {
        const bool r = m_walkRequest;
        m_walkRequest = false;
        return r;
    }
    // Anzeige im Ego-Modus statt des Baumenüs: Fadenkreuz und Tastenhinweise
    // Eigenes Auto im Ego-Modus: steht eins da, ist man an der Tür, sitzt man drin?
    struct CarHud {
        bool present = false, canEnter = false, inside = false, driving = false;
        float kmh = 0.0f;
        const char* note = nullptr; // kurze Meldung (z. B. Modellname)
        float noteAlpha = 0.0f;
    };
    void drawWalkHud(bool lampOn, bool running, const CarHud& car, float windowW, float windowH);

private:
    enum class Tab { Transport, Buildings, Civic, Utility, Nature, Terrain, Water, Demolish, View, Maps, Parks, Districts, Transit };
    Transit* m_transit = nullptr;
    Railway* m_railway = nullptr;
    void transitTray(BuildTools& tools, bool& firstTool);
    uint32_t m_districtNameFor = 0; // Stadtteil, dessen Name gerade im Textfeld steht
    char m_districtName[64] = {};

    void applyStyle();
    void loadFonts(float scale);
    float m_uiScale = 1.0f;   // Größe der Oberfläche
    float m_fontScale = 1.0f; // Schrift ist für diese Größe gebaut
    void buildSelectionPanel(BuildTools& tools, LotCollection& lots);
    int m_housePageRequest = -1; // Test: Seite des Hausfensters, die beim nächsten Bild vorne ist
    // Ausgewählte Kreuzung (Regel, Vorfahrt, Ampelphasen, Fahrwege) oder Straße (Spuren)
    void buildTrafficPanel(BuildTools& tools);
    void buildSavePanel();

    VulkanContext& m_ctx;
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    Tab m_tab = Tab::Transport; // Kategorie der aufgeklappten Werkzeugreihe
    bool m_trayOpen = false;    // Werkzeugreihe über der Leiste sichtbar
    Tab m_groupTab[4] = {Tab::Transport, Tab::Buildings, Tab::Nature, Tab::Districts}; // zuletzt offene Kategorie je Hauptgruppe
    static int groupOf(Tab t);
    int m_lastTool = -1; // um bei Tastendruck (1/2/3) den passenden Tab zu zeigen
    // Geöffneter Garten-Bauplatz (Grundstück 0 = keiner) und wo sein Symbol steht
    uint32_t m_gardenLot = 0;
    uint32_t m_gardenSlot = 0;
    float m_gardenX = 0.0f;
    float m_gardenY = 0.0f;
    float m_viewX = 0.0f;
    float m_viewZ = -1.0f;
    bool m_savesOpen = false;
    bool m_newSandbox = false; // Neue Stadt als Sandkasten (unbegrenztes Geld)
    double m_planCost = 0.0;
    int m_gameSpeed = 1;      // 0 Pause, 1..3
    int m_speedBeforePause = 1;
    bool m_planTooExpensive = false;
    bool m_walkRequest = false;
    char m_saveName[64] = "";
    std::string m_currentSave;      // zuletzt gespeichert oder geladen
    std::string m_saveStatus;
    bool m_saveError = false;
    double m_saveStatusTime = -100.0;
    std::string m_confirm;          // Rückfrage: "load:Name", "delete:Name", "new"
    SaveRequest m_saveRequest;
    const Emergency* m_emergency = nullptr;
    const Utilities* m_utilities = nullptr;
    bool m_utilityView = false; // Versorgungs-Ansicht (Leitungen und Häuser eingefärbt)
    const CityStats* m_stats = nullptr;
    CityStats* m_statsEdit = nullptr;
    bool m_budgetOpen = false;  // Haushaltsfenster (Klick auf die Stadtkasse)
    bool m_historyOpen = false; // Statistik-Fenster (Verläufe)
    void drawBudgetWindow();
    void drawHistoryWindow();
    void drawNotesWindow();
    void drawTradeWindow();
    const Trade* m_trade = nullptr;
    bool m_tradeOpen = false;
    bool m_notesOpen = false;   // Verlauf der Bürger-Meldungen
    bool m_hasJump = false;     // Klick auf eine Meldung: Kamera dorthin
    glm::vec3 m_jump{0.0f};
    StatMap m_statMap{};         // gezeigte Übersichtskarte (None = keine)
};

} // namespace tt
