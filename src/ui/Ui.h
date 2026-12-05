#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>

struct SDL_Window;
union SDL_Event;
struct ImDrawData;

namespace tt {

class VulkanContext;
class BuildTools;
class LotCollection;
struct TimeOfDay;
struct Camera;

// Benutzeroberfläche mit Dear ImGui. Vorerst: provisorische Menüleiste unten
// mit Tabs (Transport, Gebäude, Natur, Abreißen, Ansicht).
class Ui {
public:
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
    // autoGrow: Häuser stocken mit der Zeit von selbst auf
    // snowfall: Stärke des fallenden Schnees (0..1), Regler im Ansicht-Tab
    void buildMenu(BuildTools& tools, LotCollection& lots, bool& dreamStyle, TimeOfDay& time, bool& autoGrow,
                   float& snowfall);
    // Symbole auf freien Garten-Bauplätzen (nur beim Auswählen); Klick öffnet die Auswahl
    void buildGardenMarkers(BuildTools& tools, LotCollection& lots, const Camera& camera, float windowW, float windowH);
    // Beim Grundstückzeichnen: Symbole auf den Garten-Bauplätzen der Vorschau
    void drawPreviewSlots(const BuildTools& tools, const Camera& camera, float windowW, float windowH);
    // Garten-Auswahl öffnen (für Tests ohne Mausklick)
    void openGarden(uint32_t lot, uint32_t slot) { m_gardenLot = lot; m_gardenSlot = slot; }
    // Werkzeugreihe einer Kategorie aufklappen (Screenshots): 0 Straßen, 1 Wohnhäuser, 2 Öffentlich,
    // 3 Natur, 4 Gelände, 5 Wasser, 6 Abreißen, 7 Ansicht
    void openCategory(int index);
    ImDrawData* endFrame();

private:
    enum class Tab { Transport, Buildings, Civic, Nature, Terrain, Water, Demolish, View };

    void applyStyle();
    void buildSelectionPanel(BuildTools& tools, LotCollection& lots);

    VulkanContext& m_ctx;
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    Tab m_tab = Tab::Transport; // Kategorie der aufgeklappten Werkzeugreihe
    bool m_trayOpen = false;    // Werkzeugreihe über der Leiste sichtbar
    int m_lastTool = -1; // um bei Tastendruck (1/2/3) den passenden Tab zu zeigen
    // Geöffneter Garten-Bauplatz (Grundstück 0 = keiner) und wo sein Symbol steht
    uint32_t m_gardenLot = 0;
    uint32_t m_gardenSlot = 0;
    float m_gardenX = 0.0f;
    float m_gardenY = 0.0f;
};

} // namespace tt
