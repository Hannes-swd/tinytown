#include "ui/Ui.h"

#include "city/HouseLayout.h"
#include "city/HouseStyle.h"
#include "city/Lots.h"
#include "city/RoadNetwork.h"
#include "game/BuildTools.h"
#include "game/DayNight.h"
#include "render/VkCheck.h"
#include "render/VulkanContext.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

namespace tt {

namespace {

constexpr float kBarHeight = 146.0f;

// Die Swapchain ist sRGB: die Grafikkarte wandelt beim Schreiben linear -> sRGB um.
// Deshalb hier gewohnte sRGB-Farbwerte vorher in lineare Werte umrechnen.
float toLinear(float v) { return std::pow(v, 2.2f); }
ImVec4 rgb(float r, float g, float b, float a = 1.0f) { return ImVec4(toLinear(r), toLinear(g), toLinear(b), a); }
// Gebäudefarben: in der Szene wirken sie durch Licht und Tonwerte kräftiger,
// daher für die Legende etwas dunkler/satter darstellen
ImVec4 toIm(glm::vec3 c) { return rgb(c.r, c.g, c.b); }

void swatch(const char* id, ImVec4 color) {
    const float h = ImGui::GetTextLineHeight();
    ImGui::ColorButton(id, color, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder, ImVec2(h, h));
}

// Warme Papier-/Kartonfarben
const ImVec4 kPaper = rgb(0.96f, 0.92f, 0.84f, 0.94f);
const ImVec4 kPaperDark = rgb(0.88f, 0.82f, 0.72f, 1.0f);
const ImVec4 kInk = rgb(0.30f, 0.22f, 0.18f, 1.0f);
const ImVec4 kAccent = rgb(0.95f, 0.60f, 0.45f, 1.0f);
const ImVec4 kAccentHover = rgb(0.98f, 0.70f, 0.55f, 1.0f);

// Großer Knopf; aktiv = farbig hervorgehoben
bool toolButton(const char* label, bool active, bool enabled = true);
bool toolButton(const char* label, bool active, bool enabled) {
    if (!enabled) {
        ImGui::BeginDisabled();
    }
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAccent);
    }
    const bool pressed = ImGui::Button(label, ImVec2(150.0f, 46.0f));
    if (active) {
        ImGui::PopStyleColor(3);
    }
    if (!enabled) {
        ImGui::EndDisabled();
    }
    return pressed && enabled;
}

void hint(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, rgb(0.45f, 0.36f, 0.30f));
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

} // namespace

Ui::Ui(SDL_Window* window, VulkanContext& ctx, VkFormat depthFormat) : m_ctx(ctx) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // keine imgui.ini anlegen

    // Schrift: Segoe UI (Windows), sonst eingebaute Schrift
    const char* fontPath = "C:/Windows/Fonts/seguisb.ttf";
    if (std::filesystem::exists(fontPath)) {
        io.Fonts->AddFontFromFileTTF(fontPath, 19.0f);
    } else {
        io.Fonts->AddFontDefault();
    }
    applyStyle();

    // Eigener kleiner Descriptor-Pool für ImGui (Schrift-Textur)
    VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 16};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = 16;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    VK_CHECK(vkCreateDescriptorPool(ctx.device(), &poolInfo, nullptr, &m_pool));

    ImGui_ImplSDL3_InitForVulkan(window);

    const VkFormat colorFormat = ctx.swapchainFormat();
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_3;
    info.Instance = ctx.instance();
    info.PhysicalDevice = ctx.physicalDevice();
    info.Device = ctx.device();
    info.QueueFamily = ctx.graphicsQueueFamily();
    info.Queue = ctx.graphicsQueue();
    info.DescriptorPool = m_pool;
    info.MinImageCount = 2;
    info.ImageCount = static_cast<uint32_t>(ctx.swapchainImages().size());
    info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    info.UseDynamicRendering = true;
    info.PipelineRenderingCreateInfo = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    info.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    info.PipelineRenderingCreateInfo.pColorAttachmentFormats = &colorFormat;
    info.PipelineRenderingCreateInfo.depthAttachmentFormat = depthFormat; // Szene-Pass hat Tiefenpuffer
    ImGui_ImplVulkan_Init(&info);
}

Ui::~Ui() {
    vkDeviceWaitIdle(m_ctx.device());
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    vkDestroyDescriptorPool(m_ctx.device(), m_pool, nullptr);
}

void Ui::applyStyle() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 14.0f;
    style.FrameRounding = 10.0f;
    style.TabRounding = 10.0f;
    style.WindowPadding = ImVec2(16.0f, 10.0f);
    style.FramePadding = ImVec2(14.0f, 8.0f);
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    style.WindowBorderSize = 0.0f;
    style.FrameBorderSize = 0.0f;
    style.TabBarBorderSize = 2.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg] = kPaper;
    c[ImGuiCol_Text] = kInk;
    c[ImGuiCol_TextDisabled] = rgb(0.62f, 0.55f, 0.50f);
    c[ImGuiCol_Button] = kPaperDark;
    c[ImGuiCol_ButtonHovered] = rgb(0.93f, 0.85f, 0.72f);
    c[ImGuiCol_ButtonActive] = kAccent;
    c[ImGuiCol_Tab] = rgb(0.90f, 0.85f, 0.76f);
    c[ImGuiCol_TabHovered] = kAccentHover;
    c[ImGuiCol_TabSelected] = kAccent;
    c[ImGuiCol_TabSelectedOverline] = kAccent;
    c[ImGuiCol_TabDimmed] = c[ImGuiCol_Tab];
    c[ImGuiCol_TabDimmedSelected] = kAccent;
    c[ImGuiCol_TabDimmedSelectedOverline] = kAccent;
    c[ImGuiCol_Separator] = kPaperDark;
    c[ImGuiCol_FrameBg] = kPaperDark;
    c[ImGuiCol_CheckMark] = kInk;
    c[ImGuiCol_Border] = kPaperDark;
}

bool Ui::processEvent(const SDL_Event& event) {
    ImGui_ImplSDL3_ProcessEvent(&event);
    const ImGuiIO& io = ImGui::GetIO();
    switch (event.type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
        return io.WantCaptureMouse;
    default:
        return false;
    }
}

bool Ui::wantsMouse() const { return ImGui::GetIO().WantCaptureMouse; }

void Ui::beginFrame() {
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
}

void Ui::buildSelectionPanel(BuildTools& tools, LotCollection& lots) {
    if (!tools.selected()) {
        return;
    }
    const BuildTools::HouseRef ref = *tools.selected();
    // Kopie: Ausbauen baut die Häuser neu, die Liste der Hitboxen wird dabei ersetzt
    std::optional<LotCollection::HouseHit> found;
    for (const LotCollection::HouseHit& h : lots.houseHits()) {
        if (h.lot == ref.lot && h.house == ref.house) {
            found = h;
            break;
        }
    }
    if (!found) {
        tools.clearSelection(); // Haus gibt es nicht mehr (abgerissen, neu berechnet)
        return;
    }
    const LotCollection::HouseHit* hit = &*found;
    const StageInfo& stage = stageInfo(hit->type);

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float width = 300.0f;
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - width - 14.0f, vp->WorkPos.y + 14.0f));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
    ImGui::Begin("Ausgewähltes Haus", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted(buildingTypeName(hit->type));
    ImGui::PopStyleColor();
    ImGui::Separator();
    const auto& palettes = builtinPalettes();
    const char* paletteName =
        hit->palette >= 0 && static_cast<size_t>(hit->palette) < palettes.size() ? palettes[static_cast<size_t>(hit->palette)].name.c_str() : "?";
    hint(stage.description);
    ImGui::Text("Geschosse: %d  (bis %d)", hit->floors, stage.maxFloors);
    ImGui::Text("Farbe: %s", paletteName);
    ImGui::Text("Höhe: %.1f m", hit->topY - hit->baseY);
    ImGui::Text("Grundfläche: %.0f x %.0f m", hit->halfSize.x * 2.0f, hit->halfSize.y * 2.0f);
    ImGui::Spacing();

    // Aufstocken / Abtragen innerhalb der Stufe
    ImGui::BeginDisabled(hit->floors >= stage.maxFloors);
    if (ImGui::Button("Aufstocken  +1", ImVec2(132, 32))) {
        lots.changeFloors(ref.lot, ref.house, 1);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(hit->floors <= std::max(stage.minFloors, 1));
    if (ImGui::Button("Abtragen  -1", ImVec2(132, 32))) {
        lots.changeFloors(ref.lot, ref.house, -1);
    }
    ImGui::EndDisabled();

    // Nächste Stufen: der Spieler wählt den Weg
    ImGui::Spacing();
    if (stage.next.empty()) {
        hint("Höchste Stufe erreicht");
    } else {
        ImGui::TextUnformatted("Ausbauen zu:");
        for (BuildingType next : stage.next) {
            ImGui::PushID(static_cast<int>(next));
            swatch("##c", toIm(buildingTypeColor(next)));
            ImGui::SameLine();
            if (ImGui::Button(buildingTypeName(next), ImVec2(-1, 32))) {
                lots.upgradeTo(ref.lot, ref.house, next);
            }
            ImGui::PopID();
        }
    }
    // Zusammenwachsen mit direkt anstoßenden Nachbarhäusern
    const std::vector<LotCollection::Neighbor> neighbors = lots.neighbors(ref.lot, ref.house);
    const int merged = lots.mergedCount(ref.lot, ref.house);
    if (!neighbors.empty() || merged > 1) {
        ImGui::Spacing();
        ImGui::TextUnformatted(merged > 1 ? "Zusammengewachsen aus mehreren Häusern" : "Zusammenwachsen mit:");
    }
    for (const LotCollection::Neighbor& n : neighbors) {
        const char* side = n.side == LotLayout::Side::Left    ? "links"
                           : n.side == LotLayout::Side::Right ? "rechts"
                           : n.side == LotLayout::Side::Back  ? "hinten"
                                                              : "vorne";
        char label[96];
        std::snprintf(label, sizeof(label), "%s %s", buildingTypeName(n.type), side);
        ImGui::PushID(static_cast<int>(n.house) + 1000);
        swatch("##n", toIm(buildingTypeColor(n.type)));
        ImGui::SameLine();
        if (ImGui::Button(label, ImVec2(-1, 30))) {
            lots.mergeWith(ref.lot, ref.house, n.house);
        }
        ImGui::PopID();
    }
    if (merged > 1 && ImGui::Button("Wieder trennen", ImVec2(-1, 28))) {
        lots.splitHouse(ref.lot, ref.house);
    }
    if (lots.isUpgraded(ref.lot, ref.house)) {
        if (ImGui::Button("Ausbau zurücknehmen", ImVec2(-1, 28))) {
            lots.resetHouse(ref.lot, ref.house);
        }
    }
    ImGui::Spacing();
    ImGui::BeginDisabled();
    ImGui::Button("Dekorieren", ImVec2(-1, 28));
    ImGui::EndDisabled();
    hint("Dekorieren kommt später");
    if (ImGui::Button("Abwählen (Esc)", ImVec2(-1, 30))) {
        tools.clearSelection();
    }
    ImGui::End();
}

void Ui::buildMenu(BuildTools& tools, LotCollection& lots, bool& dreamStyle, TimeOfDay& time, bool& autoGrow,
                   float& snowfall) {
    buildSelectionPanel(tools, lots);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float margin = 14.0f;
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + margin, vp->WorkPos.y + vp->WorkSize.y - kBarHeight - margin));
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x - margin * 2.0f, kBarHeight));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoSavedSettings;
    ImGui::Begin("Baumenü", nullptr, flags);

    // Bei Werkzeugwechsel per Taste (1/2/3) den passenden Tab zeigen
    const int toolNow = static_cast<int>(tools.tool());
    Tab forceTab = m_tab;
    bool force = false;
    if (toolNow != m_lastTool) {
        m_lastTool = toolNow;
        switch (tools.tool()) {
        case Tool::Road: forceTab = Tab::Transport; force = true; break;
        case Tool::Lot: forceTab = Tab::Buildings; force = true; break;
        case Tool::Demolish: forceTab = Tab::Demolish; force = true; break;
        case Tool::Nature: forceTab = Tab::Nature; force = true; break;
        case Tool::None: break;
        }
    }
    auto tabFlags = [&](Tab t) {
        return (force && forceTab == t) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
    };

    if (ImGui::BeginTabBar("tabs")) {
        // Rechts in der Tab-Leiste: zurück zum Auswählen
        {
            const bool selecting = tools.tool() == Tool::None;
            if (selecting) {
                ImGui::PushStyleColor(ImGuiCol_Tab, kAccent);
            }
            if (ImGui::TabItemButton(selecting ? "  Auswählen  " : "  Auswählen (Esc)  ", ImGuiTabItemFlags_Trailing)) {
                tools.setTool(Tool::None);
                m_lastTool = static_cast<int>(Tool::None);
            }
            if (selecting) {
                ImGui::PopStyleColor();
            }
        }
        // --- Transport -------------------------------------------------------
        if (ImGui::BeginTabItem("  Transport  ", nullptr, tabFlags(Tab::Transport))) {
            m_tab = Tab::Transport;
            const bool roadTool = tools.tool() == Tool::Road;
            const RoadType types[] = {RoadType::Alley, RoadType::Street, RoadType::Avenue};
            for (RoadType type : types) {
                if (toolButton(roadTypeName(type), roadTool && tools.roadType() == type)) {
                    tools.setTool(Tool::Road);
                    tools.setRoadType(type);
                    m_lastTool = static_cast<int>(Tool::Road);
                }
                ImGui::SameLine();
            }
            ImGui::BeginGroup();
            const std::string problem = tools.problemText();
            if (!problem.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, rgb(0.80f, 0.16f, 0.14f));
                ImGui::Text("So nicht möglich: %s", problem.c_str());
                ImGui::PopStyleColor();
                hint("Punkte anders setzen oder mit Rücktaste zurück");
            } else {
                hint("Linksklick setzt Punkte  ·  Shift = Ecke");
                hint("Enter / Rechtsklick = fertig  ·  rastet an Straßen und Grundstücken ein");
            }
            ImGui::EndGroup();
            ImGui::EndTabItem();
        }

        // --- Gebäude ---------------------------------------------------------
        if (ImGui::BeginTabItem("  Gebäude  ", nullptr, tabFlags(Tab::Buildings))) {
            m_tab = Tab::Buildings;
            if (toolButton("Grundstück", tools.tool() == Tool::Lot)) {
                tools.setTool(Tool::Lot);
                m_lastTool = static_cast<int>(Tool::Lot);
            }
            ImGui::SameLine();
            if (toolButton(autoGrow ? "Wachsen: an" : "Wachsen: aus", autoGrow)) {
                autoGrow = !autoGrow;
            }
            ImGui::SameLine();
            // Legende: Farbe je Gebäudetyp
            ImGui::BeginGroup();
            for (int i = 0; i < static_cast<int>(BuildingType::Count); ++i) {
                const auto type = static_cast<BuildingType>(i);
                if (i % 5 == 0) {
                    // neue Zeile
                } else {
                    ImGui::SameLine(0.0f, 18.0f);
                }
                swatch(buildingTypeName(type), toIm(buildingTypeColor(type)));
                ImGui::SameLine();
                ImGui::TextUnformatted(buildingTypeName(type));
            }
            ImGui::SameLine(0.0f, 18.0f);
            swatch("Laden", toIm(shopColor()));
            ImGui::SameLine();
            ImGui::TextUnformatted("Laden (Erdgeschoss)");
            hint("Häuser entstehen aus der Form  ·  Haus anklicken (Auswählen) = ausbauen  ·  Wachsen: Häuser stocken von selbst auf");
            ImGui::EndGroup();
            ImGui::EndTabItem();
        }

        // --- Natur: Wollbäume von Hand setzen ---------------------------------
        if (ImGui::BeginTabItem("  Natur  ", nullptr, tabFlags(Tab::Nature))) {
            m_tab = Tab::Nature;
            struct NatureButton {
                const char* label;
                const char* piece;
            };
            const NatureButton buttons[] = {{"Linde", "tree_round"},  {"Eiche", "tree_round_b"},
                                            {"Pappel", "tree_poplar"}, {"Fichte", "tree_conifer"},
                                            {"Tanne", "tree_fir"},     {"Eibe", "bush"},
                                            {"Hagebutte", "bush_berry"}, {"Laterne", "street_lamp"}};
            for (const NatureButton& nb : buttons) {
                const bool active = tools.tool() == Tool::Nature && tools.naturePiece() == nb.piece;
                ImGui::PushID(nb.piece);
                if (toolButton(nb.label, active)) {
                    tools.setTool(Tool::Nature);
                    tools.setNaturePiece(nb.piece);
                    m_lastTool = static_cast<int>(Tool::Nature);
                }
                ImGui::PopID();
                ImGui::SameLine();
            }
            ImGui::BeginGroup();
            hint("Klick setzt einen Baum oder eine Laterne  ·  Ziehen verteilt viele");
            hint("Abreißen-Werkzeug entfernt Bäume wieder");
            ImGui::EndGroup();
            ImGui::EndTabItem();
        }

        // --- Abreißen --------------------------------------------------------
        if (ImGui::BeginTabItem("  Abreißen  ", nullptr, tabFlags(Tab::Demolish))) {
            m_tab = Tab::Demolish;
            if (toolButton("Abreißen", tools.tool() == Tool::Demolish)) {
                tools.setTool(Tool::Demolish);
                m_lastTool = static_cast<int>(Tool::Demolish);
            }
            ImGui::SameLine();
            hint("Grundstück oder Straßenstück anklicken");
            ImGui::EndTabItem();
        }

        // --- Ansicht ---------------------------------------------------------
        if (ImGui::BeginTabItem("  Ansicht  ")) {
            m_tab = Tab::View;
            if (toolButton("Verträumt", dreamStyle)) {
                dreamStyle = true;
            }
            ImGui::SameLine();
            if (toolButton("Realistisch", !dreamStyle)) {
                dreamStyle = false;
            }
            ImGui::SameLine();
            ImGui::BeginGroup();
            hint("Rechte Maustaste: drehen  ·  Mittlere: schieben  ·  Mausrad: zoomen");
            hint("W A S D: schieben  ·  Q / E: drehen  ·  R / F: neigen  ·  T: Stil");
            ImGui::EndGroup();
            ImGui::SameLine();
            // Tageszeit: Uhr, Regler und Geschwindigkeit
            ImGui::BeginGroup();
            {
                const int hh = static_cast<int>(time.hour);
                const int mm = static_cast<int>((time.hour - static_cast<float>(hh)) * 60.0f);
                char clock[32];
                std::snprintf(clock, sizeof(clock), "Uhrzeit  %02d:%02d", hh, mm);
                ImGui::TextUnformatted(clock);
                ImGui::SetNextItemWidth(220.0f);
                ImGui::SliderFloat("##hour", &time.hour, 0.0f, 23.99f, "");
                if (ImGui::Button(time.speed == 0.0f ? "Weiter" : "Pause", ImVec2(70, 26))) {
                    time.speed = time.speed == 0.0f ? 1.0f : 0.0f;
                }
                ImGui::SameLine();
                if (ImGui::Button("Normal", ImVec2(70, 26))) {
                    time.speed = 1.0f;
                }
                ImGui::SameLine();
                if (ImGui::Button("Schnell", ImVec2(70, 26))) {
                    time.speed = 12.0f;
                }
            }
            ImGui::EndGroup();
            ImGui::SameLine();
            // Winter: wie stark es schneit
            ImGui::BeginGroup();
            {
                ImGui::TextUnformatted(snowfall <= 0.01f ? "Schneefall  aus" : "Schneefall");
                ImGui::SetNextItemWidth(160.0f);
                ImGui::SliderFloat("##snow", &snowfall, 0.0f, 1.0f, "");
            }
            ImGui::EndGroup();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

ImDrawData* Ui::endFrame() {
    ImGui::Render();
    return ImGui::GetDrawData();
}

} // namespace tt
