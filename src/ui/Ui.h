#pragma once

#include <vulkan/vulkan.h>

struct SDL_Window;
union SDL_Event;
struct ImDrawData;

namespace tt {

class VulkanContext;
class BuildTools;
class LotCollection;
struct TimeOfDay;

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
    ImDrawData* endFrame();

private:
    enum class Tab { Transport, Buildings, Nature, Demolish, View };

    void applyStyle();
    void buildSelectionPanel(BuildTools& tools, LotCollection& lots);

    VulkanContext& m_ctx;
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    Tab m_tab = Tab::Transport;
    int m_lastTool = -1; // um bei Tastendruck (1/2/3) den passenden Tab zu zeigen
};

} // namespace tt
