#include "ui/Ui.h"

#include "city/HouseLayout.h"
#include "city/HouseStyle.h"
#include "city/Lots.h"
#include "city/RoadNetwork.h"
#include "game/BuildTools.h"
#include "game/DayNight.h"
#include "game/Emergency.h"
#include "game/SaveGame.h"
#include "game/Traffic.h"
#include "render/RenderTypes.h"
#include "render/VkCheck.h"
#include "render/VulkanContext.h"
#include "ui/Icons.h"

#include <SDL3/SDL.h>
#include <glm/gtc/constants.hpp>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace tt {

namespace {

// Platz, den Leiste + aufgeklappte Werkzeugreihe unten höchstens brauchen
constexpr float kBarHeight = 150.0f;
constexpr float kCatSize = 48.0f;  // Kategorie-Knopf in der Leiste
constexpr float kToolSize = 44.0f; // Werkzeug-Knopf in der aufgeklappten Reihe
ImFont* g_fontBold = nullptr;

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

// Helle, ruhige Flächen mit einem warmen Akzent
const ImVec4 kPaper = rgb(0.985f, 0.98f, 0.975f, 0.96f);  // Fensterfläche
const ImVec4 kPaperDark = rgb(0.93f, 0.925f, 0.915f, 1.0f); // Knöpfe, Regler-Spur
const ImVec4 kHover = rgb(0.90f, 0.895f, 0.885f, 1.0f);
const ImVec4 kInk = rgb(0.20f, 0.21f, 0.25f, 1.0f);
const ImVec4 kMuted = rgb(0.50f, 0.51f, 0.56f, 1.0f);
const ImVec4 kAccent = rgb(0.95f, 0.50f, 0.36f, 1.0f);
const ImVec4 kAccentHover = rgb(0.97f, 0.60f, 0.47f, 1.0f);
const ImVec4 kAccentSoft = rgb(0.99f, 0.89f, 0.84f, 1.0f);
const ImVec4 kBlack = rgb(0.10f, 0.09f, 0.09f, 1.0f);

void hint(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::PushTextWrapPos(0.0f); // lange Hinweise umbrechen statt abschneiden
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

// Weicher Schatten unter einer schwebenden Fläche (hinter allen Fenstern gezeichnet)
void softShadow(ImVec2 a, ImVec2 b, float rounding) {
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    for (int i = 6; i >= 1; --i) {
        const float g = static_cast<float>(i) * 1.6f;
        d->AddRectFilled(ImVec2(a.x - g, a.y - g + 3.0f), ImVec2(b.x + g, b.y + g + 3.0f), IM_COL32(20, 22, 30, 7),
                         rounding + g);
    }
}

// Kurzer Hilfetext: Name fett, darunter grau die Erklärung
void tooltip(const char* title, const char* detail = nullptr) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 9.0f));
    ImGui::BeginTooltip();
    if (g_fontBold) {
        ImGui::PushFont(g_fontBold);
    }
    ImGui::TextUnformatted(title);
    if (g_fontBold) {
        ImGui::PopFont();
    }
    if (detail && detail[0] != '\0') {
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 280.0f);
        ImGui::TextUnformatted(detail);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    ImGui::EndTooltip();
    ImGui::PopStyleVar();
}

// Symbol-Knopf (abgerundetes Quadrat). on = gewählt (Akzentfläche), soft = zugehörig (zarte Fläche).
bool iconButton(const char* id, Icon icon, bool on, float size, const char* tip, const char* detail = nullptr,
                bool soft = false, bool enabled = true, bool framed = false) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size)) && enabled;
    const bool hov = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size, p.y + size);
    const float round = size * 0.3f;
    if (on) {
        d->AddRectFilled(p, q, ImGui::GetColorU32(hov && enabled ? kAccentHover : kAccent), round);
    } else if (held && enabled) {
        d->AddRectFilled(p, q, ImGui::GetColorU32(kHover), round);
    } else if (hov && enabled) {
        d->AddRectFilled(p, q, ImGui::GetColorU32(soft ? kAccentSoft : kPaperDark), round);
    } else if (soft) {
        d->AddRectFilled(p, q, ImGui::GetColorU32(kAccentSoft), round);
    } else if (framed) {
        d->AddRectFilled(p, q, ImGui::GetColorU32(kPaperDark), round);
    }
    if (framed && hov && enabled && !on && !held) {
        d->AddRectFilled(p, q, ImGui::GetColorU32(kHover), round);
    }
    ImU32 fg = ImGui::GetColorU32(on ? rgb(1.0f, 1.0f, 1.0f) : kInk);
    if (!enabled) {
        fg = ImGui::GetColorU32(rgb(0.75f, 0.75f, 0.78f));
    }
    drawIcon(d, icon, ImVec2(p.x + size * 0.5f, p.y + size * 0.5f), size * 0.5f, fg);
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        tooltip(tip, detail);
    }
    return pressed;
}

// Dünner senkrechter Trennstrich zwischen Knopfgruppen
void vSeparator(float height) {
    ImGui::SameLine(0.0f, 10.0f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x, p.y + height * 0.22f), ImVec2(p.x, p.y + height * 0.78f),
                                        ImGui::GetColorU32(kHover), 1.5f);
    ImGui::Dummy(ImVec2(1.0f, height));
    ImGui::SameLine(0.0f, 10.0f);
}

// Kleine Info-Kachel: Symbol + Wert (Tooltip mit Erklärung)
void chip(const char* id, Icon icon, const char* text, const char* tip) {
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float h = 30.0f;
    const float w = 10.0f + 16.0f + 7.0f + ts.x + 11.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(kPaperDark), 9.0f);
    drawIcon(d, icon, ImVec2(p.x + 18.0f, p.y + h * 0.5f), 16.0f, ImGui::GetColorU32(kMuted));
    d->AddText(ImVec2(p.x + 33.0f, p.y + (h - ts.y) * 0.5f), ImGui::GetColorU32(kInk), text);
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        tooltip(tip);
    }
}

// Überschrift in fetter Schrift
void title(const char* text, ImVec4 color = kInk) {
    if (g_fontBold) {
        ImGui::PushFont(g_fontBold);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    if (g_fontBold) {
        ImGui::PopFont();
    }
}

} // namespace

Ui::Ui(SDL_Window* window, VulkanContext& ctx, VkFormat depthFormat) : m_ctx(ctx) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // keine imgui.ini anlegen

    // Schrift: Segoe UI (Windows) normal + halbfett für Überschriften, sonst eingebaute Schrift
    const char* fontPath = "C:/Windows/Fonts/segoeui.ttf";
    const char* boldPath = "C:/Windows/Fonts/seguisb.ttf";
    if (std::filesystem::exists(fontPath)) {
        io.Fonts->AddFontFromFileTTF(fontPath, 18.0f);
    } else {
        io.Fonts->AddFontDefault();
    }
    if (std::filesystem::exists(boldPath)) {
        g_fontBold = io.Fonts->AddFontFromFileTTF(boldPath, 19.0f);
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
    style.WindowRounding = 18.0f;
    style.ChildRounding = 12.0f;
    style.FrameRounding = 10.0f;
    style.GrabRounding = 10.0f;
    style.TabRounding = 9.0f;
    style.ScrollbarRounding = 10.0f;
    style.WindowPadding = ImVec2(16.0f, 14.0f);
    style.FramePadding = ImVec2(12.0f, 7.0f);
    style.ItemSpacing = ImVec2(8.0f, 8.0f);
    style.WindowBorderSize = 0.0f;
    style.FrameBorderSize = 0.0f;
    style.TabBarBorderSize = 1.0f;
    style.GrabMinSize = 14.0f;
    style.ScrollbarSize = 10.0f;
    style.SeparatorTextBorderSize = 1.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg] = kPaper;
    c[ImGuiCol_Text] = kInk;
    c[ImGuiCol_TextDisabled] = rgb(0.68f, 0.68f, 0.72f);
    c[ImGuiCol_Button] = kPaperDark;
    c[ImGuiCol_ButtonHovered] = kHover;
    c[ImGuiCol_ButtonActive] = kAccent;
    c[ImGuiCol_Header] = kPaperDark;
    c[ImGuiCol_HeaderHovered] = kHover;
    c[ImGuiCol_HeaderActive] = kAccentSoft;
    c[ImGuiCol_Tab] = kPaperDark;
    c[ImGuiCol_TabHovered] = kHover;
    c[ImGuiCol_TabSelected] = kAccent;
    c[ImGuiCol_TabSelectedOverline] = kAccent;
    c[ImGuiCol_TabDimmed] = c[ImGuiCol_Tab];
    c[ImGuiCol_TabDimmedSelected] = kAccent;
    c[ImGuiCol_TabDimmedSelectedOverline] = kAccent;
    c[ImGuiCol_Separator] = kPaperDark;
    c[ImGuiCol_FrameBg] = kPaperDark;
    c[ImGuiCol_FrameBgHovered] = kHover;
    c[ImGuiCol_FrameBgActive] = kHover;
    c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_SliderGrabActive] = kAccentHover;
    c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_Border] = kPaperDark;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = kPaperDark;
    c[ImGuiCol_ScrollbarGrabHovered] = kHover;
    c[ImGuiCol_ScrollbarGrabActive] = kAccent;
    c[ImGuiCol_PopupBg] = rgb(1.0f, 1.0f, 1.0f, 0.98f); // Tooltips: weiß, gut lesbar
    style.PopupRounding = 10.0f;
    style.PopupBorderSize = 1.0f;
}

bool Ui::processEvent(const SDL_Event& event) {
    ImGui_ImplSDL3_ProcessEvent(&event);
    const ImGuiIO& io = ImGui::GetIO();
    switch (event.type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
        return io.WantCaptureMouse;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_TEXT_INPUT:
        return io.WantTextInput; // Tippen im Namensfeld: keine Tastenkürzel im Spiel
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

namespace {

// ---- Bausteine der Hausfenster-Seiten ---------------------------------------
constexpr float kPanelBtn = 40.0f; // Symbol-Knopf in den Seiten
constexpr float kStepBtn = 34.0f;  // Plus/Minus am Zähler
const ImVec4 kProblem = rgb(0.80f, 0.16f, 0.14f);

// Grau hinterlegter Symbol-Knopf; on = gewählt (Akzent)
bool panelButton(const char* id, Icon icon, bool on, const char* tip, const char* detail = nullptr,
                 bool enabled = true, float size = kPanelBtn) {
    return iconButton(id, icon, on, size, tip, detail, false, enabled, true);
}

// Kleine graue Zwischenüberschrift
void label(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

void problemText(const std::string& text) {
    if (text.empty()) {
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_Text, kProblem);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

float contentRight() { return ImGui::GetWindowContentRegionMax().x; }

// Zeile: Beschriftung links, rechts ein Zähler [-] Wert [+]. Rückgabe -1, 0 oder +1
int stepperRow(const char* id, const char* text, const char* value, bool canDown, bool canUp, const char* downTip,
               const char* upTip) {
    const float valueW = 70.0f;
    const float w = kStepBtn * 2.0f + valueW;
    const float y0 = ImGui::GetCursorPosY();
    ImGui::SetCursorPosY(y0 + (kStepBtn - ImGui::GetTextLineHeight()) * 0.5f);
    ImGui::TextUnformatted(text);
    ImGui::SameLine();
    ImGui::SetCursorPos(ImVec2(contentRight() - w, y0));
    ImGui::PushID(id);
    int result = 0;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + w, p.y + kStepBtn), ImGui::GetColorU32(kPaperDark),
                                              kStepBtn * 0.3f);
    if (iconButton("##down", Icon::Minus, false, kStepBtn, downTip, nullptr, false, canDown, true)) {
        result = -1;
    }
    // Feste Lage statt SameLine: SameLine richtet an der Grundlinie der Beschriftung aus und rutscht nach unten
    const ImVec2 v(p.x + kStepBtn, p.y);
    ImGui::SetCursorScreenPos(v);
    ImGui::Dummy(ImVec2(valueW, kStepBtn));
    if (g_fontBold) {
        ImGui::PushFont(g_fontBold);
    }
    const ImVec2 ts = ImGui::CalcTextSize(value);
    ImGui::GetWindowDrawList()->AddText(ImVec2(v.x + (valueW - ts.x) * 0.5f, v.y + (kStepBtn - ts.y) * 0.5f),
                                        ImGui::GetColorU32(kInk), value);
    if (g_fontBold) {
        ImGui::PopFont();
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x + kStepBtn + valueW, p.y));
    if (iconButton("##up", Icon::Plus, false, kStepBtn, upTip, nullptr, false, canUp, true)) {
        result = 1;
    }
    ImGui::PopID();
    return result;
}

// Breite Karte (volle Breite): Farbtupfer + Text, z.B. Ausbau-Ziele und Nachbarhäuser
bool cardButton(const char* id, ImVec4 dot, const char* text) {
    const float w = contentRight() - ImGui::GetCursorPosX();
    const float h = 38.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(hov ? kHover : kPaperDark), 11.0f);
    d->AddCircleFilled(ImVec2(p.x + 20.0f, p.y + h * 0.5f), 7.0f, ImGui::GetColorU32(dot), 16);
    d->AddText(ImVec2(p.x + 36.0f, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f), ImGui::GetColorU32(kInk), text);
    drawIcon(d, Icon::Up, ImVec2(p.x + w - 20.0f, p.y + h * 0.5f), 14.0f, ImGui::GetColorU32(hov ? kAccent : kMuted));
    return pressed;
}

// Farbfeld als Knopf (Dachdeckung)
bool colorButton(const char* id, ImVec4 color, bool on, const char* tip, float size) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float r = size * 0.3f;
    if (on) {
        d->AddRectFilled(p, ImVec2(p.x + size, p.y + size), ImGui::GetColorU32(kAccent), r);
    } else if (hov) {
        d->AddRectFilled(p, ImVec2(p.x + size, p.y + size), ImGui::GetColorU32(kHover), r);
    }
    const float in = on || hov ? 4.0f : 2.0f;
    d->AddRectFilled(ImVec2(p.x + in, p.y + in), ImVec2(p.x + size - in, p.y + size - in), ImGui::GetColorU32(color),
                     r - in * 0.5f);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        tooltip(tip);
    }
    return pressed;
}

// Mehrere Knöpfe nebeneinander: vor jedem außer dem ersten SameLine
struct Row {
    bool first = true;
    float gap = 8.0f;
    void next() {
        if (!first) {
            ImGui::SameLine(0.0f, gap);
        }
        first = false;
    }
};

// Hausfenster, Seite "Form": Block am Haus (vier frei verschiebbare Ecken) anbauen oder wegschneiden, Höhe einzelner Teile
void formSection(BuildTools& tools, LotCollection& lots, const BuildTools::HouseRef& ref) {
    if (!lots.canReshape(ref.lot, ref.house)) {
        hint(lots.mergedCount(ref.lot, ref.house) > 1 ? "Zusammengewachsen: Form fest"
                                                     : "Hochhäuser lassen sich nicht formen");
        return;
    }
    const HouseShape* ownShape = lots.shapeOf(ref.lot, ref.house);
    const auto resetButton = [&](Row& row) {
        if (!ownShape) {
            return;
        }
        row.next();
        if (panelButton("##reset", Icon::Reset, false, "Form zurücksetzen", "Alle Blöcke und Schnitte zurücknehmen")) {
            lots.resetShape(ref.lot, ref.house);
            tools.clearWing();
            tools.discardBlock();
            tools.clearShapeProblem();
        }
    };
    if (!tools.hasBlock()) {
        Row row;
        row.next();
        if (panelButton("##newblock", Icon::NewBlock, false, "Neuer Block",
                        "Erscheint am Haus, mit Pfeilen zum Verschieben, Drehen und für die Höhe")) {
            tools.spawnBlock();
        }
        resetButton(row);
    } else {
        label("Neuer Block");
        const int maxBlock = lots.maxWingFloors(ref.lot, ref.house);
        const int blockFloors = tools.blockFloors();
        char value[32];
        std::snprintf(value, sizeof(value), "%d / %d", blockFloors, maxBlock);
        const int step = stepperRow("block", "Geschosse", value, blockFloors > 1, blockFloors < maxBlock, "Ein Geschoss weniger",
                                    "Ein Geschoss mehr");
        if (step != 0) {
            tools.setBlockFloors(blockFloors + step);
        }
        const std::string addProblem = tools.blockProblem(false);
        const std::string cutProblem = tools.blockProblem(true);
        const bool canAdd = addProblem.empty();
        const bool canCut = cutProblem.empty();
        Row row;
        row.next();
        if (panelButton("##attach", Icon::Attach, canAdd, "Anbauen", canAdd ? "Block ans Haus bauen" : addProblem.c_str(),
                        canAdd)) {
            tools.applyBlock(false);
        }
        row.next();
        if (panelButton("##cut", Icon::Cut, canCut, "Wegschneiden",
                        canCut ? "Nimmt dort das ganze Haus weg" : cutProblem.c_str(), canCut)) {
            tools.applyBlock(true);
        }
        row.next();
        if (panelButton("##discard", Icon::Trash, false, "Block verwerfen", "Esc = zurück zum ganzen Block")) {
            tools.discardBlock();
        }
        resetButton(row);
        row.next();
        panelButton("##help", Icon::Help, false, "So geht's",
                    "Pfeile: rot/grün = verschieben, blau = Geschosse, lila = drehen\nEcke anklicken = Pfeile an der "
                    "Ecke, nochmal = frei\nEsc = zurück zum ganzen Block");
        if (!canAdd && !canCut) {
            problemText("Anbauen: " + addProblem);
            problemText("Wegschneiden: " + cutProblem);
        }
    }
    problemText(tools.shapeProblem().empty() ? std::string() : "So nicht möglich: " + tools.shapeProblem());

    // Höhe einzelner Teile (nur bei mehreren; Form neu holen, Zurücksetzen ändert sie)
    if (const HouseShape* wingShape = lots.shapeOf(ref.lot, ref.house);
        wingShape && pieceCount(*wingShape) >= 2 && !tools.hasBlock()) {
        ImGui::Spacing();
        const size_t wingCount = pieceCount(*wingShape);
        if (const std::optional<size_t> wing = tools.selectedWing()) {
            const int maxWing = lots.maxWingFloors(ref.lot, ref.house);
            const int floorsNow = lots.floorsOfWing(ref.lot, ref.house, *wing);
            const bool isBlock = *wing >= wingShape->wings.size();
            char text[48];
            std::snprintf(text, sizeof(text), "%s %zu von %zu", isBlock ? "Block" : "Flügel", *wing + 1, wingCount);
            char value[32];
            std::snprintf(value, sizeof(value), "%d / %d", floorsNow, maxWing);
            const int step = stepperRow("wing", text, value, floorsNow > 1, floorsNow < maxWing, "Ein Geschoss weniger",
                                        "Ein Geschoss mehr");
            if (step != 0) {
                lots.changeWingFloors(ref.lot, ref.house, *wing, step);
            }
            hint("Esc = Teil abwählen");
        } else {
            hint("Flügel oder Block anklicken, um seine Höhe zu ändern");
        }
    }
}

// Hausfenster, Seite "Ausbau": Geschosse, nächste Stufen, Zusammenwachsen
void upgradeSection(LotCollection& lots, const BuildTools::HouseRef& ref, const LotCollection::HouseHit* hit,
                    const StageInfo& stage) {
    char value[32];
    std::snprintf(value, sizeof(value), "%d / %d", hit->floors, stage.maxFloors);
    const int step = stepperRow("floors", "Geschosse", value, hit->floors > std::max(stage.minFloors, 1),
                                hit->floors < stage.maxFloors, "Abtragen", "Aufstocken");
    if (step != 0) {
        lots.changeFloors(ref.lot, ref.house, step);
    }

    // Nächste Stufen: der Spieler wählt den Weg
    ImGui::Spacing();
    if (stage.next.empty()) {
        hint("Höchste Stufe erreicht");
    } else {
        label("Ausbauen zu");
        for (BuildingType next : stage.next) {
            ImGui::PushID(static_cast<int>(next));
            if (cardButton("##next", toIm(buildingTypeColor(next)), buildingTypeName(next))) {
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
        label(merged > 1 ? "Zusammengewachsen aus mehreren Häusern" : "Zusammenwachsen mit");
    }
    for (const LotCollection::Neighbor& n : neighbors) {
        const char* side = n.side == LotLayout::Side::Left    ? "links"
                           : n.side == LotLayout::Side::Right ? "rechts"
                           : n.side == LotLayout::Side::Back  ? "hinten"
                                                              : "vorne";
        char text[96];
        std::snprintf(text, sizeof(text), "%s %s", buildingTypeName(n.type), side);
        ImGui::PushID(static_cast<int>(n.house) + 1000);
        if (cardButton("##n", toIm(buildingTypeColor(n.type)), text)) {
            lots.mergeWith(ref.lot, ref.house, n.house);
        }
        ImGui::PopID();
    }
    const bool upgraded = lots.isUpgraded(ref.lot, ref.house);
    if (merged > 1 || upgraded) {
        ImGui::Spacing();
        Row row;
        if (merged > 1) {
            row.next();
            if (panelButton("##split", Icon::Split, false, "Wieder trennen")) {
                lots.splitHouse(ref.lot, ref.house);
            }
        }
        if (upgraded) {
            row.next();
            if (panelButton("##undo", Icon::Reset, false, "Ausbau zurücknehmen")) {
                lots.resetHouse(ref.lot, ref.house);
            }
        }
    }
}

// Reihe mit den vier Fensterarten; active wird hervorgehoben. Rückgabe: angeklickte Art (-1 keine)
int openingKindRow(const char* id, int active, const char* detail, bool keepRow = false) {
    static const char* const kNames[4] = {"Hohes Fenster", "Kleines Fenster", "Bogenfenster", "Tür"};
    static const Icon kIcons[4] = {Icon::WinTall, Icon::WinSmall, Icon::WinArch, Icon::Door};
    int pressed = -1;
    ImGui::PushID(id);
    for (int k = 0; k < 4; ++k) {
        if (k > 0) {
            ImGui::SameLine(0.0f, 8.0f);
        }
        ImGui::PushID(k);
        if (panelButton("##k", kIcons[k], k == active, kNames[k], detail)) {
            pressed = k;
        }
        ImGui::PopID();
    }
    ImGui::PopID();
    if (keepRow) {
        ImGui::SameLine(0.0f, 8.0f);
    }
    return pressed;
}

// Hausfenster, Seite "Fenster": ausgewähltes Fenster ändern, neue hinzufügen
void windowSection(BuildTools& tools, LotCollection& lots, const BuildTools::HouseRef& ref) {
    if (!lots.canEditFacade(ref.lot, ref.house)) {
        hint("Bei Hochhäusern und öffentlichen Gebäuden lassen sich die Fenster nicht bearbeiten");
        return;
    }
    // Regler für die Größe: Wert beim Ziehen festhalten, übernommen wird beim Loslassen
    static glm::vec2 sliderScale(100.0f);
    static bool sliding = false;
    if (const std::optional<FacadeOpening> sel = tools.selectedWindow()) {
        const FacadeWindow w = sel->window;
        const bool door = w.kind == OpeningKind::Door;
        label(door ? "Ausgewählte Tür" : "Ausgewähltes Fenster");
        const int kind = openingKindRow("art", static_cast<int>(w.kind), "Art ändern");
        if (kind >= 0 && kind != static_cast<int>(w.kind)) {
            FacadeWindow n = w;
            n.kind = static_cast<OpeningKind>(kind);
            if (n.kind == OpeningKind::Door && w.y < 2.0f) {
                n.y = 0.0f; // Tür im Erdgeschoss: auf den Boden
            } else if (door && w.y < 0.5f) {
                n.y = 0.9f; // aus der Tür wird ein Fenster mit Brüstung
            }
            tools.changeWindow(n);
        }
        Row row;
        row.next();
        if (panelButton("##shutters", Icon::Shutters, w.shutters && !door, "Fensterläden", nullptr, !door)) {
            FacadeWindow n = w;
            n.shutters = !w.shutters;
            tools.changeWindow(n);
        }
        row.next();
        if (panelButton("##flowerbox", Icon::Flowerbox, w.flowerbox && !door, "Blumenkasten", nullptr, !door)) {
            FacadeWindow n = w;
            n.flowerbox = !w.flowerbox;
            tools.changeWindow(n);
        }
        row.next();
        if (panelButton("##balcony", Icon::Balcony, w.balcony, "Balkon")) {
            FacadeWindow n = w;
            n.balcony = !w.balcony;
            tools.changeWindow(n);
        }
        vSeparator(kPanelBtn);
        row.first = true;
        row.next();
        if (panelButton("##normal", Icon::Reset, false, "Normale Größe", nullptr,
                        glm::distance(w.scale, glm::vec2(1.0f)) >= 0.005f)) {
            FacadeWindow n = w;
            n.scale = glm::vec2(1.0f);
            tools.changeWindow(n);
        }
        row.next();
        if (panelButton("##remove", Icon::Trash, false, "Entfernen", "Taste Entf")) {
            tools.removeSelectedWindow();
        }
        if (!sliding) {
            sliderScale = w.scale * 100.0f;
        }
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##breite", &sliderScale.x, 40.0f, 300.0f, "Breite %.0f %%");
        const bool widthActive = ImGui::IsItemActive();
        const bool widthDone = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##hoehe", &sliderScale.y, 40.0f, 300.0f, "Höhe %.0f %%");
        const bool heightActive = ImGui::IsItemActive();
        const bool heightDone = ImGui::IsItemDeactivatedAfterEdit();
        sliding = widthActive || heightActive;
        if (widthDone || heightDone) {
            FacadeWindow n = w;
            n.scale = glm::clamp(sliderScale / 100.0f, glm::vec2(0.4f), glm::vec2(3.0f));
            tools.changeWindow(n);
        }
        hint("Pfeile: rot = zur Seite, blau = hoch/runter, grün = Größe  ·  nochmal anklicken = frei");
    } else {
        sliding = false;
        hint("Fenster oder Tür am Haus anklicken = auswählen");
    }
    ImGui::Spacing();
    label("Neu hinzufügen");
    const std::optional<OpeningKind> add = tools.addKind();
    const FacadeEdits* edits = lots.facadeEdits(ref.lot, ref.house);
    const bool canReset = edits != nullptr && (!edits->windows.empty() || !edits->removed.empty());
    const int pick = openingKindRow("neu", add ? static_cast<int>(*add) : -1,
                                    "Wählen, dann auf die Wand klicken (mehrere nacheinander)  ·  Esc = fertig",
                                    canReset);
    if (pick >= 0) {
        if (add && static_cast<int>(*add) == pick) {
            tools.setAddKind(std::nullopt); // nochmal = aus
        } else {
            tools.setAddKind(static_cast<OpeningKind>(pick));
        }
    }
    if (canReset) {
        vSeparator(kPanelBtn);
        if (panelButton("##resetall", Icon::Reset, false, "Alle Fenster zurücksetzen")) {
            tools.resetFacade();
        }
    }
    if (add) {
        hint("Auf die Wand klicken = setzen  ·  Esc = fertig");
    }
    problemText(tools.windowProblem());
}

// Hausfenster, Seite "Deko": Efeu malen oder wachsen lassen, Eiszapfen, Blumenkästen, Radierer
void decoSection(BuildTools& tools, LotCollection& lots, const BuildTools::HouseRef& ref) {
    if (!lots.canEditFacade(ref.lot, ref.house)) {
        hint("Hochhäuser und öffentliche Gebäude lassen sich hier nicht schmücken");
        return;
    }
    using DecoTool = BuildTools::DecoTool;
    struct Item {
        const char* label;
        DecoTool tool;
        Icon icon;
        const char* detail;
    };
    static const Item kItems[] = {
        {"Efeu malen", DecoTool::IvyBrush, Icon::Brush, "Gedrückt halten und über die Wand ziehen. Fenster und Türen bleiben frei."},
        {"Efeu wächst", DecoTool::IvyGrow, Icon::IvyGrow, "Auf die Wand klicken: der Efeu rankt von dort nach oben, um die Fenster herum."},
        {"Eiszapfen", DecoTool::Icicles, Icon::Icicles, "Auf die Wand klicken. Rasten über Fenstern und an der Oberkante ein."},
        {"Blumenkasten", DecoTool::Flowerbox, Icon::Flowerbox, "Auf die Wand klicken. Rastet unter den Fenstern ein."},
        {"Radierer", DecoTool::Eraser, Icon::Eraser, "Gedrückt halten: nimmt Efeu, Eiszapfen und Blumenkästen weg, auch die von selbst gewachsenen."}};
    Row row;
    const Item* activeItem = nullptr;
    for (const Item& it : kItems) {
        row.next();
        ImGui::PushID(static_cast<int>(it.tool));
        const bool on = tools.decoTool() == it.tool;
        if (on) {
            activeItem = &it;
        }
        if (panelButton("##deco", it.icon, on, it.label, it.detail)) {
            tools.setDecoTool(it.tool);
        }
        ImGui::PopID();
    }
    const FacadeEdits* edits = lots.facadeEdits(ref.lot, ref.house);
    if (edits != nullptr && (!edits->deco.empty() || !edits->erased.empty())) {
        vSeparator(kPanelBtn);
        if (panelButton("##resetdeco", Icon::Reset, false, "Alle Deko zurücksetzen")) {
            tools.resetDeco();
        }
    }
    const DecoTool tool = tools.decoTool();
    if (tool == DecoTool::IvyBrush || tool == DecoTool::Eraser) {
        float radius = tools.decoBrush();
        ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderFloat("##pinsel", &radius, 0.3f, 2.0f, "Pinsel %.1f m")) {
            tools.setDecoBrush(radius);
        }
    }
    if (activeItem) {
        hint(activeItem->detail);
    }
}

// Hausfenster, Seite "Dach": Form, Neigung, Überstand, First, Deckung (ganzes Haus oder ausgewählter Teil),
// Aufbauten setzen/auswählen
void roofSection(BuildTools& tools, LotCollection& lots, const BuildTools::HouseRef& ref) {
    if (!lots.canEditFacade(ref.lot, ref.house)) {
        hint("Hochhäuser und öffentliche Gebäude haben ein festes Dach");
        return;
    }
    const int target = tools.roofTarget();
    const HouseShape* shape = lots.shapeOf(ref.lot, ref.house);
    const bool multi = shape != nullptr && pieceCount(*shape) >= 2;
    {
        char text[48];
        if (target >= 0) {
            std::snprintf(text, sizeof(text), "Nur Teil %d", target + 1);
        } else {
            std::snprintf(text, sizeof(text), "Ganzes Haus");
        }
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
        if (target >= 0 || multi) {
            ImGui::SameLine();
            hint(target >= 0 ? "Esc = ganzes Haus" : "Teil anklicken = nur sein Dach");
        }
    }

    RoofSettings r = lots.roofSettings(ref.lot, ref.house, target);
    const RoofSettings before = r;
    const char* autoLabel = target >= 0 ? "Wie das Haus" : "Automatisch";
    // Form
    label("Form");
    struct Kind {
        const char* label;
        int kind;
        Icon icon;
    };
    const Kind kinds[] = {{autoLabel, -1, Icon::Auto},
                          {"Satteldach", static_cast<int>(RoofKind::GableEaves), Icon::RoofGable},
                          {"Walmdach", static_cast<int>(RoofKind::Hip), Icon::RoofHip},
                          {"Mansarddach", static_cast<int>(RoofKind::Mansard), Icon::RoofMansard},
                          {"Flachdach", static_cast<int>(RoofKind::Flat), Icon::RoofFlat},
                          {"Treppengiebel", kRoofStepped, Icon::RoofStepped}};
    {
        Row row;
        for (const Kind& k : kinds) {
            row.next();
            ImGui::PushID(k.kind + 10);
            if (panelButton("##kind", k.icon, r.kind == k.kind, k.label)) {
                r.kind = k.kind;
            }
            ImGui::PopID();
        }
    }
    if (shape != nullptr && target >= static_cast<int>(shapeWings(*shape).size())) {
        hint("Freie Blöcke bekommen ein Walm- oder Flachdach");
    }
    const bool flat = r.kind == static_cast<int>(RoofKind::Flat);
    // Neigung und Überstand: Regler ganz links = automatisch; gebaut wird beim Loslassen
    static float pitch = 0.0f;
    static float overhang = 0.0f;
    static bool sliding = false;
    if (!sliding) {
        pitch = r.pitchDeg > 0.0f ? r.pitchDeg : 14.0f;
        overhang = r.overhang >= 0.0f ? r.overhang : -0.05f;
    }
    bool active = false;
    if (!flat) {
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##neigung", &pitch, 14.0f, 60.0f, pitch < 15.0f ? "Neigung: automatisch" : "Neigung %.0f°");
        active = active || ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            r.pitchDeg = pitch < 15.0f ? 0.0f : pitch;
        }
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##ueberstand", &overhang, -0.05f, 1.2f,
                           overhang < 0.0f ? "Überstand: automatisch" : "Überstand %.2f m");
        active = active || ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            r.overhang = overhang < 0.0f ? -1.0f : overhang;
        }
    }
    sliding = active;
    // First und Deckung
    if (!flat && r.kind != kRoofStepped) {
        label("First");
        const char* names[] = {target >= 0 ? "Wie das Haus" : "Automatisch", "Längs", "Quer"};
        const Icon icons[] = {Icon::Auto, Icon::RidgeAlong, Icon::RidgeAcross};
        Row row;
        for (int i = 0; i < 3; ++i) {
            row.next();
            ImGui::PushID(i + 40);
            if (panelButton("##ridge", icons[i], r.ridge == i - 1, names[i])) {
                r.ridge = i - 1;
            }
            ImGui::PopID();
        }
    }
    label("Deckung");
    {
        const char* materials[] = {autoLabel, "Rote Ziegel", "Braune Ziegel", "Schiefer", "Kupfer", "Holzschindeln", "Blech"};
        const ImVec4 colors[] = {kPaperDark,
                                 rgb(0.72f, 0.27f, 0.20f),
                                 rgb(0.46f, 0.29f, 0.19f),
                                 rgb(0.29f, 0.32f, 0.37f),
                                 rgb(0.36f, 0.63f, 0.53f),
                                 rgb(0.64f, 0.47f, 0.30f),
                                 rgb(0.64f, 0.66f, 0.69f)};
        Row row;
        row.gap = 6.0f;
        for (size_t i = 0; i < std::size(materials); ++i) {
            row.next();
            ImGui::PushID(static_cast<int>(i) + 60);
            const bool on = static_cast<size_t>(r.material) == i;
            const bool pressed = i == 0 ? panelButton("##mat", Icon::Auto, on, materials[i], nullptr, true, 38.0f)
                                        : colorButton("##mat", colors[i], on, materials[i], 38.0f);
            if (pressed) {
                r.material = static_cast<RoofMaterial>(i);
            }
            ImGui::PopID();
        }
    }
    if (r.kind != before.kind || r.pitchDeg != before.pitchDeg || r.overhang != before.overhang || r.ridge != before.ridge ||
        r.material != before.material) {
        lots.setRoofSettings(ref.lot, ref.house, target, r);
    }

    // Aufbauten
    ImGui::Spacing();
    label("Aufbauten");
    if (const std::optional<RoofItemInfo> sel = tools.selectedRoofItem()) {
        const char* name = sel->kind == RoofItemKind::Dormer ? "Gaube" : (sel->kind == RoofItemKind::Chimney ? "Schornstein" : "Dachfenster");
        const float y0 = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(y0 + (kPanelBtn - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::Text("%s%s", name, sel->edited < 0 ? " (von selbst)" : "");
        ImGui::SameLine();
        ImGui::SetCursorPos(ImVec2(contentRight() - kPanelBtn, y0));
        if (panelButton("##removeitem", Icon::Trash, false, "Entfernen", "Taste Entf  ·  nochmal anklicken = verschieben")) {
            tools.removeSelectedRoofItem();
        }
    }
    const std::optional<RoofItemKind> add = tools.roofAdd();
    struct Item {
        const char* label;
        RoofItemKind kind;
        Icon icon;
    };
    const Item items[] = {{"Gaube", RoofItemKind::Dormer, Icon::Dormer},
                          {"Schornstein", RoofItemKind::Chimney, Icon::Chimney},
                          {"Dachfenster", RoofItemKind::Skylight, Icon::Skylight}};
    Row row;
    for (const Item& it : items) {
        row.next();
        ImGui::PushID(static_cast<int>(it.kind) + 80);
        if (panelButton("##add", it.icon, add == it.kind, it.label,
                        "Wählen, dann aufs Dach klicken (mehrere nacheinander)  ·  Esc = fertig\nVorhandene anklicken = "
                        "auswählen")) {
            tools.setRoofAdd(add == it.kind ? std::nullopt : std::optional<RoofItemKind>(it.kind));
        }
        ImGui::PopID();
    }
    const FacadeEdits* edits = lots.facadeEdits(ref.lot, ref.house);
    if (edits != nullptr && !edits->roofEmpty()) {
        vSeparator(kPanelBtn);
        if (panelButton("##resetroof", Icon::Reset, false, "Ganzes Dach zurücksetzen")) {
            tools.resetRoof();
        }
    }
    hint(add ? "Aufs Dach klicken = setzen  ·  Esc = fertig" : "Aufbau am Dach anklicken = auswählen");
    problemText(tools.roofProblem());
}

} // namespace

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
    // Geformte Häuser haben eine Hitbox je Flügel: Höhe über alle
    for (const LotCollection::HouseHit& h : lots.houseHits()) {
        if (h.lot == ref.lot && h.house == ref.house) {
            found->baseY = std::min(found->baseY, h.baseY);
            found->topY = std::max(found->topY, h.topY);
        }
    }
    const LotCollection::HouseHit* hit = &*found;
    const StageInfo& stage = stageInfo(hit->type);

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float width = 350.0f;
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - width - 16.0f, vp->WorkPos.y + 16.0f));
    // höchstens bis über die Leiste unten, sonst rollen
    const float maxHeight = std::max(200.0f, vp->WorkSize.y - kBarHeight - 48.0f);
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, maxHeight));
    ImGui::Begin("Ausgewähltes Haus", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        softShadow(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), ImGui::GetStyle().WindowRounding);
    }
    const float right = ImGui::GetWindowContentRegionMax().x;

    // Kopfzeile: Name fett links, Schließen rechts
    const auto header = [&](const char* name) {
        const float y = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(y + 3.0f);
        title(name);
        ImGui::SetCursorPos(ImVec2(right - 30.0f, y));
        if (iconButton("##close", Icon::Close, false, 30.0f, "Abwählen", "Esc")) {
            tools.clearSelection();
        }
    };
    // Info-Kacheln nebeneinander, bei Platzmangel in die nächste Zeile
    bool firstChip = true;
    const auto flowChip = [&](const char* id, Icon icon, const char* text, const char* tip) {
        const float w = 10.0f + 16.0f + 7.0f + ImGui::CalcTextSize(text).x + 11.0f;
        if (!firstChip) {
            ImGui::SameLine(0.0f, 6.0f);
            if (ImGui::GetCursorPosX() + w > right) {
                ImGui::NewLine();
            }
        }
        firstChip = false;
        chip(id, icon, text, tip);
    };
    char buf[96];

    // Abgebrannt: nur Wiederaufbau (sofort oder automatisch nach einer Weile)
    if (hit->ruin) {
        header("Ruine");
        hint("Das Haus ist abgebrannt, weil keine Feuerwehr rechtzeitig kam.");
        const float left = m_emergency ? m_emergency->rebuildIn(ref.lot, ref.house) : -1.0f;
        if (left >= 0.0f) {
            std::snprintf(buf, sizeof(buf), "Wird in %d:%02d Min. von selbst neu gebaut", static_cast<int>(left) / 60,
                          static_cast<int>(left) % 60);
            hint(buf);
        }
        ImGui::Spacing();
        if (cardButton("##rebuild", kAccent, "Jetzt wieder aufbauen")) {
            lots.setRuin(ref.lot, ref.house, false);
        }
        ImGui::End();
        return;
    }

    // Öffentliche Gebäude: eigene Ausbaustufen statt Geschosse/Typwechsel
    if (const Lot* civicLot = lots.lot(ref.lot); civicLot && civicLot->civic != CivicType::None) {
        const CivicInfo& info = civicInfo(civicLot->civic);
        const int level = civicLot->civicLevel;
        header(info.name);
        hint(info.levels[level - 1]);
        ImGui::Spacing();
        std::snprintf(buf, sizeof(buf), "%.1f m", hit->topY - hit->baseY);
        flowChip("##h", Icon::Height, buf, "Höhe");
        std::snprintf(buf, sizeof(buf), "%.0f x %.0f m", hit->halfSize.x * 2.0f, hit->halfSize.y * 2.0f);
        flowChip("##a", Icon::Area, buf, "Grundfläche");
        flowChip("##s", Icon::Palette, lots.cityStyleName(hit->lot), "Stadt-Stil");
        // Wachen: Einsatzbereich (Kreis am Boden) und Fahrzeuge
        if (const StationInfo* st = m_emergency ? m_emergency->station(ref.lot) : nullptr) {
            std::snprintf(buf, sizeof(buf), "%.0f m", st->radius);
            flowChip("##r", Icon::Area, buf, "Reichweite (Kreis am Boden). Ausbauen vergrößert sie.");
            std::snprintf(buf, sizeof(buf), "%d / %d frei", st->vehicles - std::min(st->busy, st->vehicles), st->vehicles);
            flowChip("##v", civicLot->civic == CivicType::FireStation ? Icon::Fire
                            : civicLot->civic == CivicType::Hospital  ? Icon::Hospital
                                                                       : Icon::Police,
                     buf, "Einsatzfahrzeuge (mehr durch Ausbauen und größere Fläche)");
        }
        ImGui::Spacing();
        ImGui::Spacing();

        // Ausbaustufe: Punkte, rechts Zurückbauen / Ausbauen
        const float rowY = ImGui::GetCursorPosY();
        const float bs = 36.0f;
        ImGui::SetCursorPosY(rowY + (bs - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::TextUnformatted("Ausbaustufe");
        ImGui::PopStyleColor();
        ImGui::SameLine(0.0f, 12.0f);
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImDrawList* d = ImGui::GetWindowDrawList();
            for (int i = 0; i < kCivicMaxLevel; ++i) {
                const ImVec2 c(p.x + 7.0f + static_cast<float>(i) * 20.0f, p.y + ImGui::GetTextLineHeight() * 0.5f);
                if (i < level) {
                    d->AddCircleFilled(c, 6.0f, ImGui::GetColorU32(kAccent), 16);
                } else {
                    d->AddCircle(c, 6.0f, ImGui::GetColorU32(kHover), 16, 2.0f);
                }
            }
        }
        ImGui::SetCursorPos(ImVec2(right - 2.0f * bs - 6.0f, rowY));
        if (iconButton("##down", Icon::Down, false, bs, "Zurückbauen", nullptr, false, level > 1)) {
            lots.setCivicLevel(ref.lot, level - 1, tools.roads());
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (iconButton("##up", Icon::Up, level < kCivicMaxLevel, bs, "Ausbauen",
                       level < kCivicMaxLevel ? info.levels[level] : "Höchste Stufe erreicht", false,
                       level < kCivicMaxLevel)) {
            lots.setCivicLevel(ref.lot, level + 1, tools.roads());
        }
        ImGui::Spacing();
        hint("Hof: Garten-Symbol anklicken = Anbau");
        ImGui::End();
        return;
    }

    header(buildingTypeName(hit->type));
    hint(stage.description);
    ImGui::Spacing();
    const auto& palettes = builtinPalettes();
    const char* paletteName =
        hit->palette >= 0 && static_cast<size_t>(hit->palette) < palettes.size() ? palettes[static_cast<size_t>(hit->palette)].name.c_str() : "?";
    std::snprintf(buf, sizeof(buf), "%d / %d", hit->floors, stage.maxFloors);
    flowChip("##f", Icon::Floors, buf, "Geschosse (höchstens)");
    std::snprintf(buf, sizeof(buf), "%.1f m", hit->topY - hit->baseY);
    flowChip("##h", Icon::Height, buf, "Höhe");
    const HouseShape* ownShape = lots.shapeOf(ref.lot, ref.house);
    if (ownShape) {
        std::snprintf(buf, sizeof(buf), "%.0f m²", shapeArea(*ownShape));
        flowChip("##a", Icon::Area, buf, pieceCount(*ownShape) > 1 ? "Grundfläche (mehrere Teile)" : "Grundfläche");
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f x %.0f m", hit->halfSize.x * 2.0f, hit->halfSize.y * 2.0f);
        flowChip("##a", Icon::Area, buf, "Grundfläche");
    }
    flowChip("##c", Icon::Palette, paletteName, "Farbe");
    flowChip("##s", Icon::House, lots.cityStyleName(hit->lot), "Stadt-Stil");
    ImGui::Spacing();
    ImGui::Spacing();

    // Bearbeiten: Segment-Leiste mit Symbolen (Form, Fenster, Deko, Dach, Ausbau).
    // Hat jemand anders den Modus umgestellt (z.B. die Test-Schalter), springt die passende Seite nach vorne.
    enum Page { PageForm, PageWindows, PageDeco, PageRoof, PageUpgrade, PageCount };
    static int page = PageForm;
    static BuildTools::HouseMode lastSet = BuildTools::HouseMode::Form;
    if (tools.houseMode() != lastSet) {
        switch (tools.houseMode()) {
        case BuildTools::HouseMode::Windows: page = PageWindows; break;
        case BuildTools::HouseMode::Deco: page = PageDeco; break;
        case BuildTools::HouseMode::Roof: page = PageRoof; break;
        default: page = PageForm; break;
        }
    }
    struct Segment {
        Icon icon;
        const char* name;
        const char* detail;
    };
    const Segment segments[PageCount] = {
        {Icon::Form, "Form", "Blöcke anbauen oder wegschneiden, Höhe einzelner Teile"},
        {Icon::Window, "Fenster", "Fenster und Türen setzen, verschieben und ändern"},
        {Icon::Deco, "Deko", "Efeu, Eiszapfen und Blumenkästen"},
        {Icon::Roof, "Dach", "Dachform, Neigung, Gauben und Schornsteine"},
        {Icon::Upgrade, "Ausbau", "Geschosse, Gebäudestufe, Zusammenwachsen"},
    };
    {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float inner = right - ImGui::GetCursorPosX();
        const float h = 46.0f;
        const float segW = inner / static_cast<float>(PageCount);
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(p0, ImVec2(p0.x + inner, p0.y + h), ImGui::GetColorU32(kPaperDark), 13.0f);
        for (int i = 0; i < PageCount; ++i) {
            const ImVec2 a(p0.x + segW * static_cast<float>(i), p0.y);
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##seg", ImVec2(segW, h))) {
                page = i;
            }
            const bool hov = ImGui::IsItemHovered();
            ImGui::PopID();
            ImU32 fg = ImGui::GetColorU32(hov ? kInk : kMuted);
            if (i == page) {
                const ImVec2 s0(a.x + 4.0f, a.y + 4.0f);
                const ImVec2 s1(a.x + segW - 4.0f, a.y + h - 4.0f);
                d->AddRectFilled(ImVec2(s0.x, s0.y + 1.5f), ImVec2(s1.x, s1.y + 1.5f), IM_COL32(20, 22, 30, 22), 10.0f);
                d->AddRectFilled(s0, s1, IM_COL32(255, 255, 255, 255), 10.0f);
                fg = ImGui::GetColorU32(kAccent);
            }
            drawIcon(d, segments[i].icon, ImVec2(a.x + segW * 0.5f, a.y + h * 0.5f), 22.0f, fg);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                tooltip(segments[i].name, segments[i].detail);
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + h + 12.0f));
    }
    switch (page) {
    case PageWindows: windowSection(tools, lots, ref); break;
    case PageDeco: decoSection(tools, lots, ref); break;
    case PageRoof: roofSection(tools, lots, ref); break;
    case PageUpgrade: upgradeSection(lots, ref, hit, stage); break;
    default: formSection(tools, lots, ref); break;
    }
    BuildTools::HouseMode mode = BuildTools::HouseMode::Form;
    if (page == PageWindows) {
        mode = BuildTools::HouseMode::Windows;
    } else if (page == PageDeco) {
        mode = BuildTools::HouseMode::Deco;
    } else if (page == PageRoof) {
        mode = BuildTools::HouseMode::Roof;
    }
    tools.setHouseMode(mode);
    lastSet = mode;
    ImGui::End();
}

namespace {

// Knopf mit Text (abgerundet); on = gewählt (Akzent)
bool pillButton(const char* id, const char* text, bool on, float w, float h, const char* tip = nullptr,
                bool dot = false) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(on ? kAccent : hov ? kHover : kPaperDark), 10.0f);
    const ImVec2 ts = ImGui::CalcTextSize(text);
    d->AddText(ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f),
               on ? IM_COL32(255, 255, 255, 255) : ImGui::GetColorU32(kInk), text);
    if (dot) { // läuft gerade (Ampelphase)
        d->AddCircleFilled(ImVec2(p.x + w - 8.0f, p.y + 8.0f), 3.5f, IM_COL32(60, 200, 90, 255), 10);
    }
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        tooltip(tip);
    }
    return pressed;
}

} // namespace

void Ui::buildTrafficPanel(BuildTools& tools) {
    Traffic* traffic = tools.traffic();
    const uint32_t node = tools.selectedJunction();
    const uint32_t road = tools.selectedRoad();
    if (traffic == nullptr || (node == 0 && road == 0) || tools.selected()) {
        return;
    }
    const RoadNetwork::Edge* edge = road != 0 ? tools.roads().edge(road) : nullptr;
    if (node == 0 && edge == nullptr) {
        return;
    }

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float width = 350.0f;
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - width - 16.0f, vp->WorkPos.y + 16.0f));
    const float maxHeight = std::max(200.0f, vp->WorkSize.y - kBarHeight - 48.0f);
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, maxHeight));
    ImGui::Begin("Verkehr", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        softShadow(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), ImGui::GetStyle().WindowRounding);
    }
    const float right = ImGui::GetWindowContentRegionMax().x;
    const auto header = [&](const char* name) {
        const float y = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(y + 3.0f);
        title(name);
        ImGui::SetCursorPos(ImVec2(right - 30.0f, y));
        if (iconButton("##close", Icon::Close, false, 30.0f, "Abwählen", "Esc")) {
            tools.clearTrafficSelection();
        }
    };
    char buf[96];

    // ---- Straße: Spuren je Richtung ----------------------------------------------
    if (node == 0) {
        header(roadTypeName(edge->type));
        std::snprintf(buf, sizeof(buf), "%.1f m breit", edge->width);
        hint(buf);
        ImGui::Spacing();
        if (maxLanes(edge->type) <= 1) {
            hint(edge->oneWay ? "Einbahn-Gassen haben zwei Spuren in Fahrtrichtung."
                              : "Gassen haben in jeder Richtung genau eine Spur.");
        } else {
            std::snprintf(buf, sizeof(buf), "%d", edge->oneWay ? 2 * edge->lanes : edge->lanes);
            const int step = stepperRow("lanes", edge->oneWay ? "Spuren (Einbahn)" : "Spuren je Richtung", buf,
                                        edge->lanes > 1, edge->lanes < maxLanes(edge->type),
                                        edge->oneWay ? "Zwei Spuren weniger" : "Eine Spur weniger",
                                        edge->oneWay ? "Zwei Spuren mehr" : "Eine Spur mehr");
            if (step != 0) {
                tools.setSelectedRoadLanes(edge->lanes + step);
            }
            hint("Mehr Spuren machen die Straße breiter; Grundstücke daneben werden zurückgeschnitten. "
                 "Langsame Fahrzeuge werden links überholt.");
        }
        // Einbahnstraße: an/aus, Richtung umdrehen
        ImGui::Spacing();
        {
            const float w = (right - ImGui::GetCursorPosX() - 6.0f) * 0.5f;
            if (pillButton("##oneway", "Einbahnstraße", edge->oneWay, w, 34.0f,
                           edge->oneWay ? "Wieder in beide Richtungen befahrbar machen"
                                        : "Nur noch in eine Richtung befahrbar (alle Spuren zeigen in eine Richtung)")) {
                tools.setSelectedRoadOneWay(!edge->oneWay);
            }
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::BeginDisabled(!edge->oneWay);
            if (pillButton("##reverse", "Richtung umdrehen", false, w, 34.0f, "Autos fahren danach andersherum")) {
                tools.reverseSelectedRoad();
            }
            ImGui::EndDisabled();
        }
        if (edge->oneWay) {
            hint("Die Pfeile auf der Fahrbahn zeigen die Fahrtrichtung.");
        }
        ImGui::End();
        return;
    }

    // ---- Kreuzung ---------------------------------------------------------------
    header("Kreuzung");
    const JunctionSettings& settings = traffic->junction(node);
    const JunctionRule rule = settings.rule;
    {
        const JunctionRule rules[4] = {JunctionRule::RightBeforeLeft, JunctionRule::PriorityRoad,
                                       JunctionRule::TrafficLight, JunctionRule::AllWayStop};
        const char* names[4] = {"Rechts vor links", "Vorfahrtstraße", "Ampel", "Alle halten (Stop)"};
        const char* tips[4] = {"Wer von rechts kommt, hat Vorfahrt",
                               "Eine Straße hat Vorfahrt, die anderen \"Vorfahrt achten\" oder \"Stop\"",
                               "Ampeln mit Phasen", "Stoppschild an jeder Zufahrt: wer zuerst hält, fährt zuerst"};
        const float w = (right - ImGui::GetCursorPosX() - 6.0f) * 0.5f;
        for (int i = 0; i < 4; ++i) {
            if (i % 2 == 1) {
                ImGui::SameLine(0.0f, 6.0f);
            }
            ImGui::PushID(i);
            if (pillButton("##rule", names[i], rule == rules[i], w, 34.0f, tips[i]) && rule != rules[i]) {
                traffic->editJunction(node).rule = rules[i];
                traffic->applyJunction(node);
                tools.setJunctionPhase(-1);
            }
            ImGui::PopID();
        }
    }
    ImGui::Spacing();

    if (rule == JunctionRule::RightBeforeLeft) {
        hint("Wer von rechts kommt, fährt zuerst. Linksabbieger lassen den Gegenverkehr durch.");
    } else if (rule == JunctionRule::AllWayStop) {
        hint("An jeder Zufahrt steht ein Stoppschild. Alle halten, wer zuerst gehalten hat, fährt zuerst.");
    } else if (rule == JunctionRule::PriorityRoad) {
        // Skizze der Kreuzung, gedreht wie die Kamera: Arme anklicken = Vorfahrt an/aus
        label("Vorfahrt (gelb) - Arm anklicken:");
        const auto armList = traffic->arms(node);
        const std::vector<uint32_t> prio = traffic->priorityEdges(node);
        const float size = 120.0f;
        const ImVec2 p0(ImGui::GetCursorScreenPos().x + (right - ImGui::GetCursorPosX() - size) * 0.5f,
                        ImGui::GetCursorScreenPos().y + 4.0f);
        const ImVec2 c(p0.x + size * 0.5f, p0.y + size * 0.5f);
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(p0, ImVec2(p0.x + size, p0.y + size), ImGui::GetColorU32(kPaperDark), 14.0f);
        float fx = m_viewX;
        float fz = m_viewZ;
        const float fl = std::sqrt(fx * fx + fz * fz);
        if (fl > 1e-4f) {
            fx /= fl;
            fz /= fl;
        } else {
            fx = 0.0f;
            fz = -1.0f;
        }
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        for (size_t i = 0; i < armList.size(); ++i) {
            const glm::vec2 dir = armList[i].second;
            // Bildschirm: rechts = Kamera-rechts, oben = Blickrichtung
            const float sx = dir.x * -fz + dir.y * fx;
            const float sy = -(dir.x * fx + dir.y * fz);
            const ImVec2 tip(c.x + sx * size * 0.4f, c.y + sy * size * 0.4f);
            const bool isPrio = std::find(prio.begin(), prio.end(), armList[i].first) != prio.end();
            const float dx = mouse.x - tip.x;
            const float dy = mouse.y - tip.y;
            const bool hov = dx * dx + dy * dy < 16.0f * 16.0f && ImGui::IsWindowHovered();
            const ImU32 col = isPrio ? IM_COL32(240, 180, 0, 255) : ImGui::GetColorU32(kMuted);
            d->AddLine(c, tip, col, isPrio ? 12.0f : 9.0f);
            d->AddCircleFilled(tip, hov ? 14.0f : 11.0f, hov ? ImGui::GetColorU32(kAccent) : col, 20);
            if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                std::vector<uint32_t> next = prio;
                if (isPrio) {
                    next.erase(std::remove(next.begin(), next.end(), armList[i].first), next.end());
                } else {
                    next.push_back(armList[i].first);
                }
                traffic->editJunction(node).priority = next;
                traffic->applyJunction(node);
            }
            if (hov) {
                tooltip(isPrio ? "Vorfahrt wegnehmen" : "Vorfahrt geben");
            }
        }
        d->AddCircleFilled(c, 9.0f, ImGui::GetColorU32(kInk), 16);
        ImGui::Dummy(ImVec2(right - ImGui::GetCursorPosX(), size + 8.0f));
        hint(settings.priority.empty() ? "Automatisch: die breiteste Straße hat Vorfahrt."
                                       : "Eigene Wahl. Alle Arme abwählen = wieder automatisch.");
        bool stop = settings.stopSigns;
        if (ImGui::Checkbox("Nebenstraßen: Stop statt Vorfahrt achten", &stop)) {
            traffic->editJunction(node).stopSigns = stop;
            traffic->applyJunction(node);
        }
    } else if (rule == JunctionRule::TrafficLight) {
        const std::vector<SignalPhase>& list = traffic->phases(node);
        const int count = static_cast<int>(list.size());
        const int running = traffic->currentPhase(node);
        int phase = tools.junctionPhase();
        if (phase >= count) {
            phase = count - 1;
            tools.setJunctionPhase(phase);
        }
        label("Ampelphasen");
        Row row;
        row.gap = 6.0f;
        row.next();
        if (pillButton("##moves", "Fahrwege", phase < 0, 84.0f, 34.0f, "Fahrwege sperren oder neu anlegen")) {
            tools.setJunctionPhase(-1);
        }
        for (int i = 0; i < count; ++i) {
            row.next();
            if (ImGui::GetCursorPosX() + 40.0f > right) {
                ImGui::NewLine();
            }
            char tip[64];
            std::snprintf(tip, sizeof(tip), "Phase %d: %.0f s grün%s", i + 1, list[static_cast<size_t>(i)].duration,
                          i == running ? " (läuft gerade)" : "");
            ImGui::PushID(i);
            std::snprintf(buf, sizeof(buf), "%d", i + 1);
            if (pillButton("##phase", buf, phase == i, 40.0f, 34.0f, tip, i == running)) {
                tools.setJunctionPhase(i);
            }
            ImGui::PopID();
        }
        row.next();
        if (ImGui::GetCursorPosX() + 34.0f > right) {
            ImGui::NewLine();
        }
        if (panelButton("##addphase", Icon::Plus, false, "Neue Phase", "Danach Pfeile anklicken, die grün haben",
                        count < 8, 34.0f)) {
            traffic->editPhases(node).push_back(SignalPhase{10.0f, {}});
            tools.setJunctionPhase(static_cast<int>(traffic->phases(node).size()) - 1);
        }
        ImGui::Spacing();
        if (phase >= 0) {
            const float dur = list[static_cast<size_t>(phase)].duration;
            std::snprintf(buf, sizeof(buf), "%.0f s", dur);
            const int step = stepperRow("dur", "Grünzeit", buf, dur > 3.0f, dur < 90.0f, "1 s kürzer", "1 s länger");
            if (step != 0) {
                auto& edit = traffic->editPhases(node);
                edit[static_cast<size_t>(phase)].duration = std::clamp(dur + static_cast<float>(step), 3.0f, 90.0f);
            }
            hint("Pfeile anklicken = in dieser Phase grün oder rot. Gesperrte Fahrwege sind grau.");
            Row prow;
            prow.next();
            if (panelButton("##delphase", Icon::Trash, false, "Phase löschen", nullptr, count > 1)) {
                auto& edit = traffic->editPhases(node);
                edit.erase(edit.begin() + phase);
                tools.setJunctionPhase(std::min(phase, static_cast<int>(edit.size()) - 1));
            }
            prow.next();
            if (panelButton("##autophase", Icon::Auto, false, "Phasen automatisch",
                            "Gegenüberliegende Zufahrten haben gemeinsam grün", !settings.phases.empty())) {
                traffic->editJunction(node).phases.clear();
                tools.setJunctionPhase(-1);
            }
        } else {
            hint(settings.phases.empty() ? "Phasen: automatisch. Eine Nummer anklicken, um sie zu ändern."
                                         : "Phasen: eigene. Eine Nummer anklicken, um sie zu ändern.");
        }
        // Freie Fahrwege, die in keiner Phase grün sind: dort käme nie jemand durch
        int never = 0;
        const auto all = traffic->arrows(node, -1);
        for (const JunctionArrow& a : all) {
            if (!a.enabled) {
                continue;
            }
            bool green = false;
            for (const SignalPhase& ph : traffic->phases(node)) {
                green = green || std::find(ph.green.begin(), ph.green.end(), a.movement) != ph.green.end();
            }
            never += green ? 0 : 1;
        }
        if (never > 0) {
            std::snprintf(buf, sizeof(buf), "%d Fahrweg%s in keiner Phase grün - dort fährt niemand.", never,
                          never == 1 ? " ist" : "e sind");
            problemText(buf);
        }
    }

    // ---- Fahrwege ---------------------------------------------------------------
    if (tools.junctionPhase() < 0) {
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        label("Fahrwege");
        hint("Pfeil anklicken = sperren/freigeben. Vom Würfel am Spurende zu einer anderen Spur ziehen = neuer "
             "Fahrweg.");
        Row row;
        row.next();
        const bool changed = !settings.forbidden.empty() || !settings.added.empty();
        if (panelButton("##resetmoves", Icon::Reset, false, "Fahrwege zurücksetzen", "Alle wie automatisch", changed)) {
            traffic->resetMovements(node);
        }
    }
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Spielstände
// ---------------------------------------------------------------------------
namespace {
std::vector<SaveInfo> g_saveList;
bool g_saveListDirty = true;
} // namespace

Ui::SaveRequest Ui::takeSaveRequest() { return std::exchange(m_saveRequest, {}); }

void Ui::setSaveResult(const std::string& text, bool error) {
    m_saveStatus = text;
    m_saveError = error;
    m_saveStatusTime = ImGui::GetTime();
    g_saveListDirty = true;
}

void Ui::setCurrentSave(const std::string& name) {
    m_currentSave = name;
    std::snprintf(m_saveName, sizeof(m_saveName), "%s", name.c_str());
}

void Ui::quickSave() {
    if (m_currentSave.empty()) {
        m_savesOpen = true; // noch kein Name: Fenster zum Benennen
        return;
    }
    m_saveRequest = {SaveRequest::Kind::Save, m_currentSave};
}

void Ui::buildSavePanel() {
    if (!m_savesOpen) {
        g_saveListDirty = true; // beim nächsten Öffnen frisch einlesen
        m_confirm.clear();
        return;
    }
    if (g_saveListDirty) {
        g_saveList = listSaves();
        g_saveListDirty = false;
    }
    if (m_saveName[0] == '\0') {
        std::snprintf(m_saveName, sizeof(m_saveName), "%s", m_currentSave.empty() ? "Meine Stadt" : m_currentSave.c_str());
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float width = 490.0f;
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.42f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, vp->WorkSize.y - kBarHeight - 32.0f));
    ImGui::Begin("Spielstände", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        softShadow(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), ImGui::GetStyle().WindowRounding);
    }
    const float right = ImGui::GetWindowContentRegionMax().x;
    {
        const float y = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(y + 3.0f);
        title("Spielstände");
        ImGui::SetCursorPos(ImVec2(right - 30.0f, y));
        if (iconButton("##close", Icon::Close, false, 30.0f, "Schließen")) {
            m_savesOpen = false;
        }
    }
    hint(m_currentSave.empty() ? "Diese Stadt ist noch nicht gespeichert." : ("Aktuelle Stadt: " + m_currentSave).c_str());
    ImGui::Spacing();

    // ---- Speichern unter einem Namen ---------------------------------------------
    label("Speichern unter");
    const std::string wanted = sanitizeSaveName(m_saveName);
    bool exists = false;
    for (const SaveInfo& s : g_saveList) {
        exists = exists || s.name == wanted;
    }
    const bool confirmSave = m_confirm == "save:" + wanted;
    const char* saveText = confirmSave ? "Überschreiben!" : exists ? "Überschreiben" : "Speichern";
    const float btnW = ImGui::CalcTextSize(saveText).x + 30.0f;
    ImGui::SetNextItemWidth(right - ImGui::GetCursorPosX() - btnW - 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 8.0f));
    const bool enter = ImGui::InputText("##savename", m_saveName, sizeof(m_saveName), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopStyleVar();
    ImGui::SameLine(0.0f, 8.0f);
    const bool click = pillButton("##save", saveText, confirmSave, btnW, ImGui::GetFrameHeight() + 4.0f,
                                  exists ? "Es gibt schon einen Spielstand mit diesem Namen" : nullptr);
    if (click || enter) {
        if (exists && !confirmSave && wanted != m_currentSave) {
            m_confirm = "save:" + wanted; // fremden Spielstand erst nach zweitem Klick überschreiben
        } else {
            m_saveRequest = {SaveRequest::Kind::Save, wanted};
            m_confirm.clear();
        }
    }
    if (ImGui::GetTime() - m_saveStatusTime < 5.0 && !m_saveStatus.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, m_saveError ? kProblem : rgb(0.20f, 0.55f, 0.28f));
        ImGui::TextWrapped("%s", m_saveStatus.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // ---- Liste ---------------------------------------------------------------------
    label("Gespeicherte Städte");
    if (g_saveList.empty()) {
        hint("Noch keine.");
    }
    const float rowH = 54.0f;
    const float listH = std::min(static_cast<float>(g_saveList.size()) * (rowH + 6.0f), 330.0f);
    if (!g_saveList.empty()) {
        ImGui::BeginChild("##list", ImVec2(right - ImGui::GetCursorPosX(), listH), ImGuiChildFlags_None);
    }
    for (size_t i = 0; i < g_saveList.size(); ++i) {
        const SaveInfo& s = g_saveList[i];
        ImGui::PushID(static_cast<int>(i));
        const float w = ImGui::GetContentRegionAvail().x;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* d = ImGui::GetWindowDrawList();
        const bool current = s.name == m_currentSave;
        d->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH), ImGui::GetColorU32(current ? kAccentSoft : kPaperDark), 11.0f);
        // Text nicht unter die Knöpfe laufen lassen
        d->PushClipRect(p, ImVec2(p.x + w - 34.0f - 8.0f - 70.0f - 12.0f, p.y + rowH), true);
        if (g_fontBold) {
            ImGui::PushFont(g_fontBold);
        }
        d->AddText(ImVec2(p.x + 12.0f, p.y + 7.0f), ImGui::GetColorU32(kInk), s.name.c_str());
        if (g_fontBold) {
            ImGui::PopFont();
        }
        char info[128];
        if (s.valid) {
            std::snprintf(info, sizeof(info), "%s  ·  %u Grundstücke  ·  %u Straßen", formatSaveTime(s.time).c_str(), s.lots,
                          s.roads);
        } else {
            std::snprintf(info, sizeof(info), "nicht lesbar (andere Version?)");
        }
        d->AddText(ImVec2(p.x + 12.0f, p.y + 29.0f), ImGui::GetColorU32(s.valid ? kMuted : kProblem), info);
        d->PopClipRect();

        const std::string loadKey = "load:" + s.name;
        const std::string delKey = "delete:" + s.name;
        const float by = p.y + (rowH - 34.0f) * 0.5f;
        if (m_confirm == loadKey || m_confirm == delKey) {
            // Rückfrage in der Zeile: Ja / Nein
            const bool load = m_confirm == loadKey;
            const char* yes = load ? "Ja, laden" : "Ja, löschen";
            const float yw = ImGui::CalcTextSize(yes).x + 24.0f;
            ImGui::SetCursorScreenPos(ImVec2(p.x + w - yw - 44.0f - 6.0f - 8.0f, by));
            if (pillButton("##yes", yes, true, yw, 34.0f,
                           load ? "Die aktuelle Stadt wird ersetzt (nicht Gespeichertes geht verloren)" : "Kann nicht rückgängig gemacht werden")) {
                m_saveRequest = {load ? SaveRequest::Kind::Load : SaveRequest::Kind::Delete, s.name};
                m_confirm.clear();
            }
            ImGui::SetCursorScreenPos(ImVec2(p.x + w - 44.0f - 8.0f, by));
            if (pillButton("##no", "Nein", false, 44.0f, 34.0f)) {
                m_confirm.clear();
            }
        } else {
            ImGui::SetCursorScreenPos(ImVec2(p.x + w - 34.0f - 8.0f - 70.0f - 6.0f, by));
            if (s.valid && pillButton("##load", "Laden", false, 70.0f, 34.0f, "Diese Stadt laden")) {
                m_confirm = loadKey;
            }
            ImGui::SetCursorScreenPos(ImVec2(p.x + w - 34.0f - 8.0f, by));
            if (panelButton("##del", Icon::Trash, false, "Spielstand löschen", nullptr, true, 34.0f)) {
                m_confirm = delKey;
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + rowH + 6.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    }
    if (!g_saveList.empty()) {
        ImGui::EndChild();
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // ---- Neue Stadt ------------------------------------------------------------------
    if (m_confirm == "new") {
        hint("Leere Landschaft beginnen? Nicht Gespeichertes geht verloren.");
        Row row;
        row.next();
        if (pillButton("##newyes", "Ja, neue Stadt", true, 150.0f, 34.0f)) {
            m_saveRequest = {SaveRequest::Kind::NewCity, {}};
            m_confirm.clear();
        }
        row.next();
        if (pillButton("##newno", "Abbrechen", false, 100.0f, 34.0f)) {
            m_confirm.clear();
        }
    } else if (pillButton("##new", "Neue Stadt", false, 120.0f, 34.0f, "Leere Landschaft ohne Straßen und Häuser")) {
        m_confirm = "new";
    }
    ImGui::SameLine();
    ImGui::SetCursorPosX(right - 150.0f);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8.0f);
    label("Strg+S = speichern");
    ImGui::End();
}

void Ui::openCategory(int index) {
    if (index < 0 || index > static_cast<int>(Tab::View)) {
        return;
    }
    m_tab = static_cast<Tab>(index);
    m_trayOpen = true;
    m_lastTool = static_cast<int>(Tool::None); // beim Start ist kein Werkzeug aktiv: Reihe nicht gleich zuklappen
}

void Ui::buildMenu(BuildTools& tools, LotCollection& lots, bool& dreamStyle, TimeOfDay& time, bool& autoGrow,
                   float& snowfall) {
    buildSelectionPanel(tools, lots);
    buildTrafficPanel(tools);
    buildSavePanel();

    // Zu welcher Kategorie gehört das aktive Werkzeug?
    const auto categoryOf = [&](Tool t, Tab& out) {
        switch (t) {
        case Tool::Road:
        case Tool::Circle: out = Tab::Transport; return true;
        case Tool::Lot: out = tools.civic() != CivicType::None ? Tab::Civic : Tab::Buildings; return true;
        case Tool::Demolish: out = Tab::Demolish; return true;
        case Tool::Nature: out = Tab::Nature; return true;
        case Tool::Terrain: out = Tab::Terrain; return true;
        case Tool::River:
        case Tool::RiverFill: out = Tab::Water; return true;
        case Tool::None: break;
        }
        return false;
    };
    // Werkzeugwechsel per Taste (1/2/3, Esc): passende Reihe auf- oder zuklappen
    const int toolNow = static_cast<int>(tools.tool());
    if (toolNow != m_lastTool) {
        m_lastTool = toolNow;
        Tab t = Tab::Transport;
        if (categoryOf(tools.tool(), t)) {
            m_tab = t;
            m_trayOpen = t != Tab::Demolish;
        } else if (m_tab != Tab::View) {
            m_trayOpen = false;
        }
    }
    Tab activeCat = Tab::Transport;
    const bool hasCat = categoryOf(tools.tool(), activeCat);
    const auto use = [&](Tool t) {
        tools.setTool(t);
        m_lastTool = static_cast<int>(tools.tool());
    };

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoFocusOnAppearing;
    const float centerX = vp->WorkPos.x + vp->WorkSize.x * 0.5f;

    // ---- Leiste: Auswählen | Kategorien | Ansicht ------------------------------
    ImGui::SetNextWindowPos(ImVec2(centerX, vp->WorkPos.y + vp->WorkSize.y - 16.0f), ImGuiCond_Always,
                            ImVec2(0.5f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(9.0f, 9.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, kCatSize * 0.3f + 9.0f);
    ImGui::Begin("Leiste", nullptr, flags);
    float barTop = 0.0f;
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        softShadow(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), kCatSize * 0.3f + 9.0f);
        barTop = wp.y;
    }
    if (iconButton("##select", Icon::Select, tools.tool() == Tool::None, kCatSize, "Auswählen",
                   "Haus oder Garten-Symbol anklicken  ·  Esc")) {
        use(Tool::None);
        if (m_tab != Tab::View) {
            m_trayOpen = false;
        }
    }
    vSeparator(kCatSize);
    struct Category {
        Tab tab;
        Icon icon;
        const char* name;
        const char* detail;
    };
    const Category categories[] = {
        {Tab::Transport, Icon::Road, "Straßen", "Gasse, Straße oder Hauptstraße ziehen  ·  Taste 1"},
        {Tab::Buildings, Icon::House, "Wohnhäuser", "Grundstücke zeichnen, Häuser wachsen lassen  ·  Taste 2"},
        {Tab::Civic, Icon::Civic, "Öffentliche Gebäude", "Feuerwehr, Krankenhaus, Schule, Kirche und mehr"},
        {Tab::Nature, Icon::Tree, "Natur", "Bäume, Büsche und Laternen setzen"},
        {Tab::Terrain, Icon::Mountain, "Gelände", "Gelände heben und senken"},
        {Tab::Water, Icon::Water, "Wasser", "Bäche und Flüsse zeichnen, Wasser auffüllen"},
        {Tab::Demolish, Icon::Demolish, "Abreißen", "Grundstück, Straßenstück oder Baum anklicken  ·  Taste 3"},
    };
    bool first = true;
    for (const Category& c : categories) {
        if (!first) {
            ImGui::SameLine();
        }
        first = false;
        const bool on = hasCat && activeCat == c.tab;
        const bool soft = !on && m_trayOpen && m_tab == c.tab;
        ImGui::PushID(static_cast<int>(c.tab));
        if (iconButton("##cat", c.icon, on, kCatSize, c.name, c.detail, soft)) {
            if (c.tab == Tab::Demolish) {
                use(on ? Tool::None : Tool::Demolish);
                m_tab = Tab::Demolish;
                m_trayOpen = false;
            } else if (m_trayOpen && m_tab == c.tab) {
                m_trayOpen = false; // zweiter Klick klappt die Reihe zu, das Werkzeug bleibt
            } else {
                m_tab = c.tab;
                m_trayOpen = true;
                if (!on) {
                    switch (c.tab) {
                    case Tab::Transport: use(Tool::Road); break;
                    case Tab::Buildings: use(Tool::Lot); break;
                    case Tab::Civic:
                        tools.setCivic(CivicType::FireStation);
                        m_lastTool = static_cast<int>(tools.tool());
                        break;
                    case Tab::Nature: use(Tool::Nature); break;
                    case Tab::Terrain: use(Tool::Terrain); break;
                    case Tab::Water: use(Tool::River); break;
                    default: break;
                    }
                }
            }
        }
        ImGui::PopID();
    }
    vSeparator(kCatSize);
    {
        const bool on = m_trayOpen && m_tab == Tab::View;
        if (iconButton("##view", Icon::View, on, kCatSize, "Ansicht", "Stil, Tageszeit, Schneefall, Steuerung")) {
            m_tab = Tab::View;
            m_trayOpen = !on;
        }
        ImGui::SameLine();
        if (iconButton("##saves", Icon::Save, m_savesOpen, kCatSize, "Spielstände", "Speichern, Laden, neue Stadt  ·  Strg+S")) {
            m_savesOpen = !m_savesOpen;
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(3);

    if (!m_trayOpen || m_tab == Tab::Demolish) {
        return;
    }

    // ---- Aufgeklappte Werkzeugreihe über der Leiste ----------------------------
    ImGui::SetNextWindowPos(ImVec2(centerX, barTop - 10.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, kToolSize * 0.3f + 8.0f);
    ImGui::Begin("Werkzeuge", nullptr, flags);
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        softShadow(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), kToolSize * 0.3f + 8.0f);
    }
    const float rowY = ImGui::GetCursorPosY();
    bool firstTool = true;
    const auto next = [&] {
        if (!firstTool) {
            ImGui::SameLine();
        }
        firstTool = false;
    };
    // Element mit Höhe h mittig in die Reihe setzen (Gruppe in voller Reihenhöhe)
    const auto centered = [&](float h, auto&& body) {
        next();
        ImGui::BeginGroup();
        ImGui::Dummy(ImVec2(0.0f, kToolSize));
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::SetCursorPosY(rowY + (kToolSize - h) * 0.5f);
        body();
        ImGui::EndGroup();
    };
    const auto tool = [&](const char* id, Icon icon, bool on, const char* name, const char* detail) {
        next();
        return iconButton(id, icon, on, kToolSize, name, detail);
    };
    // Zeichnen: Kurven oder Ecken (Straßen, Grundstücke, Flüsse)
    const auto curveToggle = [&] {
        next();
        vSeparator(kToolSize);
        firstTool = true;
        const bool curve = tools.curveMode();
        if (tool("##curve", curve ? Icon::CurveMode : Icon::CornerMode, curve,
                 curve ? "Zeichnen: Kurven (K)" : "Zeichnen: Ecken (K)",
                 "Klick oder K schaltet um\nStrg gedrückt halten = nächster Punkt andersherum\nVorhandene Punkte "
                 "anfassen und ziehen = verschieben  ·  Strg+Klick = rund/eckig")) {
            tools.setCurveMode(!curve);
        }
    };

    switch (m_tab) {
    case Tab::Transport: {
        const bool roadTool = tools.tool() == Tool::Road;
        const RoadType types[] = {RoadType::Alley,  RoadType::Street, RoadType::Avenue,
                                  RoadType::Street, RoadType::Avenue, RoadType::Footpath};
        const bool walks[] = {false, false, false, true, true, false};
        const Icon icons[] = {Icon::Alley, Icon::Street, Icon::Avenue, Icon::StreetWalk, Icon::AvenueWalk, Icon::Footpath};
        const char* names[] = {"Gasse", "Straße", "Hauptstraße", "Straße mit Gehweg", "Hauptstraße mit Gehweg", "Gehweg"};
        for (int i = 0; i < 6; ++i) {
            ImGui::PushID(i);
            const char* help = i == 5 ? "Nur für Fußgänger, z. B. neben Straßen ohne Gehweg\nQuer über eine Straße "
                                        "gezogen wird er zum Zebrastreifen (Autos warten)"
                                      : "Linksklick setzt Punkte\nEnter / Rechtsklick = fertig  ·  rastet an Straßen und "
                                        "Grundstücken ein";
            if (tool("##road", icons[i], roadTool && tools.roadType() == types[i] && tools.roadSidewalk() == walks[i],
                     names[i], help)) {
                use(Tool::Road);
                tools.setRoadType(types[i], walks[i]);
            }
            ImGui::PopID();
        }
        // Spuren je Richtung für neue Straßen (Gasse immer eine)
        if (roadTool && maxLanes(tools.roadType()) > 1) {
            next();
            vSeparator(kToolSize);
            firstTool = true;
            const char* laneNames[3] = {"1 Spur", "2 Spuren", "3 Spuren"};
            for (int n = 1; n <= 3; ++n) {
                next();
                ImGui::PushID(20 + n);
                const float w = ImGui::CalcTextSize(laneNames[n - 1]).x + 22.0f;
                if (pillButton("##lanes", laneNames[n - 1], tools.roadLanes() == n, w, kToolSize,
                               "Fahrstreifen je Richtung (auch später: Straße anklicken)")) {
                    tools.setRoadLanes(n);
                }
                ImGui::PopID();
            }
        }
        // Einbahnstraße: Fahrtrichtung = Zeichenrichtung (Gasse, Straße, Hauptstraße, auch mit Gehweg)
        if (roadTool && isCarRoad(tools.roadType())) {
            next();
            vSeparator(kToolSize);
            firstTool = true;
            next();
            const char* label = "Einbahn";
            const float w = ImGui::CalcTextSize(label).x + 22.0f;
            if (pillButton("##oneway", label, tools.roadOneWay(), w, kToolSize,
                           "Einbahnstraße: Autos fahren nur in Zeichenrichtung (vom ersten zum letzten Punkt)\n"
                           "Alle Spuren zeigen in eine Richtung. Später: Straße anklicken = umdrehen oder ausschalten")) {
                tools.setRoadOneWay(!tools.roadOneWay());
            }
        }
        curveToggle();
        // Kreis-Werkzeug: Mitte klicken, Maus zieht den Radius auf, Klick baut
        next();
        vSeparator(kToolSize);
        firstTool = true;
        {
            const CircleKind kinds[] = {CircleKind::Roundabout, CircleKind::Star, CircleKind::Plaza};
            const Icon circleIcons[] = {Icon::Roundabout, Icon::StarPlaza, Icon::Plaza};
            const char* names[] = {"Kreisverkehr", "Sternplatz", "Runder Platz"};
            const char* details[] = {
                "Ringstraße mit rundem Platz in der Mitte\nMitte klicken, Maus = Größe, Klick = bauen  ·  Straßen "
                "an den Ring anschließen",
                "Kreisverkehr mit sechs Straßen strahlenförmig nach außen\nMitte klicken, Maus = Größe, Klick = bauen",
                "Gepflasterter runder Platz mit Brunnen und Bäumen\nMitte klicken, Maus = Größe, Klick = bauen"};
            for (int i = 0; i < 3; ++i) {
                ImGui::PushID(10 + i);
                if (tool("##circle", circleIcons[i], tools.tool() == Tool::Circle && tools.circleKind() == kinds[i],
                         names[i], details[i])) {
                    tools.setCircleKind(kinds[i]);
                    m_lastTool = static_cast<int>(tools.tool());
                }
                ImGui::PopID();
            }
        }
        const std::string problem = tools.problemText();
        if (!problem.empty()) {
            const std::string text = "So nicht möglich: " + problem;
            centered(ImGui::GetTextLineHeight(), [&] {
                ImGui::PushStyleColor(ImGuiCol_Text, rgb(0.80f, 0.16f, 0.14f));
                ImGui::TextUnformatted(text.c_str());
                ImGui::PopStyleColor();
            });
        }
        break;
    }
    case Tab::Buildings: {
        if (tool("##lot", Icon::Lot, tools.tool() == Tool::Lot && tools.civic() == CivicType::None, "Grundstück",
                 "Fläche zeichnen: Linksklick setzt Ecken, Enter = fertig\nHäuser entstehen aus der Form  ·  Haus "
                 "anklicken (Auswählen) = ausbauen")) {
            use(Tool::Lot);
        }
        curveToggle();
        if (tool("##grow", Icon::Grow, autoGrow, autoGrow ? "Wachsen: an" : "Wachsen: aus",
                 "Häuser stocken mit der Zeit von selbst auf")) {
            autoGrow = !autoGrow;
        }
        next();
        iconButton("##legend", Icon::Palette, false, kToolSize, nullptr);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
            ImGui::BeginTooltip();
            title("Farben der Gebäude");
            for (int i = 0; i < static_cast<int>(BuildingType::Count); ++i) {
                const auto type = static_cast<BuildingType>(i);
                swatch(buildingTypeName(type), toIm(buildingTypeColor(type)));
                ImGui::SameLine();
                ImGui::TextUnformatted(buildingTypeName(type));
            }
            swatch("Laden", toIm(shopColor()));
            ImGui::SameLine();
            ImGui::TextUnformatted("Laden (Erdgeschoss)");
            ImGui::EndTooltip();
            ImGui::PopStyleVar();
        }
        break;
    }
    case Tab::Civic: {
        const Icon icons[] = {Icon::Fire,     Icon::Hospital, Icon::School,  Icon::Police,
                              Icon::TownHall, Icon::Church,   Icon::Library, Icon::Museum};
        for (int i = 1; i <= kCivicTypes; ++i) {
            const auto type = static_cast<CivicType>(i);
            ImGui::PushID(i);
            if (tool("##civic", icons[std::min(i - 1, 7)], tools.civic() == type, civicInfo(type).name,
                     "Fläche markieren wie ein Grundstück\nGrößere Fläche = größeres Gebäude + Hof-Plätze  ·  "
                     "anklicken = Ausbaustufe 1-3")) {
                tools.setCivic(type);
                m_lastTool = static_cast<int>(tools.tool());
            }
            ImGui::PopID();
        }
        curveToggle();
        break;
    }
    case Tab::Nature: {
        struct NatureButton {
            const char* label;
            const char* piece;
            Icon icon;
        };
        const NatureButton buttons[] = {
            {"Linde", "tree_round", Icon::TreeRound},   {"Eiche", "tree_round_b", Icon::TreeOak},
            {"Pappel", "tree_poplar", Icon::Poplar},     {"Fichte", "tree_conifer", Icon::Conifer},
            {"Tanne", "tree_fir", Icon::Fir},            {"Eibe", "bush", Icon::Bush},
            {"Hagebutte", "bush_berry", Icon::BerryBush}, {"Laterne", "street_lamp", Icon::Lamp}};
        for (const NatureButton& nb : buttons) {
            const bool active = tools.tool() == Tool::Nature && tools.naturePiece() == nb.piece;
            ImGui::PushID(nb.piece);
            if (tool("##nature", nb.icon, active, nb.label,
                     "Klick setzt  ·  Ziehen verteilt viele\nAbreißen entfernt wieder")) {
                use(Tool::Nature);
                tools.setNaturePiece(nb.piece);
            }
            ImGui::PopID();
        }
        break;
    }
    case Tab::Terrain: {
        const bool on = tools.tool() == Tool::Terrain;
        if (tool("##raise", Icon::Raise, on && tools.terrainDelta() > 0, "Heben",
                 "Klick hebt das Gelände um eine Stufe (1,5 m)\nKanten werden zu Felsböschungen")) {
            use(Tool::Terrain);
            tools.setTerrainDelta(1);
        }
        if (tool("##lower", Icon::Lower, on && tools.terrainDelta() < 0, "Senken",
                 "Klick senkt das Gelände um eine Stufe (1,5 m)\nStraßen und Grundstücke bleiben eben")) {
            use(Tool::Terrain);
            tools.setTerrainDelta(-1);
        }
        next();
        vSeparator(kToolSize);
        firstTool = true;
        struct Brush {
            const char* label;
            float radius;
            Icon icon;
        };
        const Brush brushes[] = {{"Pinsel klein", 4.0f, Icon::BrushSmall},
                                 {"Pinsel mittel", 7.0f, Icon::BrushMedium},
                                 {"Pinsel groß", 12.0f, Icon::BrushLarge}};
        for (const Brush& b : brushes) {
            ImGui::PushID(b.label);
            if (tool("##brush", b.icon, std::abs(tools.brushRadius() - b.radius) < 0.01f, b.label, nullptr)) {
                tools.setBrushRadius(b.radius);
            }
            ImGui::PopID();
        }
        break;
    }
    case Tab::Water: {
        struct Width {
            const char* label;
            float halfWidth;
            Icon icon;
        };
        const Width widths[] = {{"Bach", 2.5f, Icon::Creek}, {"Fluss", 5.0f, Icon::River}, {"Strom", 8.0f, Icon::Stream}};
        for (const Width& w : widths) {
            ImGui::PushID(w.label);
            if (tool("##river", w.icon,
                     tools.tool() == Tool::River && std::abs(tools.riverHalfWidth() - w.halfWidth) < 0.01f, w.label,
                     "Linksklick setzt Punkte  ·  Enter / Rechtsklick = fertig\nFließt in Zeichenrichtung  ·  Straßen "
                     "darüber werden Brücken")) {
                use(Tool::River);
                tools.setRiverHalfWidth(w.halfWidth);
            }
            ImGui::PopID();
        }
        curveToggle();
        next();
        vSeparator(kToolSize);
        firstTool = true;
        if (tool("##fill", Icon::Fill, tools.tool() == Tool::RiverFill, "Auffüllen", "Über das Wasser ziehen")) {
            use(Tool::RiverFill);
            tools.setBrushRadius(std::max(tools.brushRadius(), 7.0f));
        }
        break;
    }
    case Tab::View: {
        if (tool("##dream", Icon::Dream, dreamStyle, "Verträumt", "Weiche Farben, leuchtende Fenster  ·  Taste T")) {
            dreamStyle = true;
        }
        if (tool("##real", Icon::Realistic, !dreamStyle, "Realistisch", "Natürliche Farben  ·  Taste T")) {
            dreamStyle = false;
        }
        next();
        vSeparator(kToolSize);
        firstTool = true;
        // Tageszeit: Sonne/Mond, Regler, Uhrzeit, Pause, Zeitraffer
        const bool day = time.hour >= 6.5f && time.hour < 19.0f;
        centered(26.0f, [&] {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(26.0f, 26.0f));
            drawIcon(ImGui::GetWindowDrawList(), day ? Icon::Sun : Icon::Moon, ImVec2(p.x + 13.0f, p.y + 13.0f), 22.0f,
                     ImGui::GetColorU32(kInk));
        });
        const float sliderH = ImGui::GetFontSize() + 8.0f;
        centered(sliderH, [&] {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 4.0f));
            ImGui::SetNextItemWidth(170.0f);
            ImGui::SliderFloat("##hour", &time.hour, 0.0f, 23.99f, "");
            ImGui::PopStyleVar();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                tooltip("Uhrzeit");
            }
        });
        {
            const int hh = static_cast<int>(time.hour);
            const int mm = static_cast<int>((time.hour - static_cast<float>(hh)) * 60.0f);
            char clock[16];
            std::snprintf(clock, sizeof(clock), "%02d:%02d", hh, mm);
            centered(ImGui::GetTextLineHeight(), [&] { title(clock); });
        }
        if (tool("##pause", time.speed == 0.0f ? Icon::Play : Icon::Pause, false,
                 time.speed == 0.0f ? "Weiter" : "Pause", "Uhr anhalten oder weiterlaufen lassen")) {
            time.speed = time.speed == 0.0f ? 1.0f : 0.0f;
        }
        if (tool("##fast", Icon::Fast, time.speed > 1.5f, "Zeitraffer", "Zwölfmal so schnell  ·  nochmal = normal")) {
            time.speed = time.speed > 1.5f ? 1.0f : 12.0f;
        }
        next();
        vSeparator(kToolSize);
        firstTool = true;
        centered(26.0f, [&] {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(26.0f, 26.0f));
            drawIcon(ImGui::GetWindowDrawList(), Icon::Snow, ImVec2(p.x + 13.0f, p.y + 13.0f), 22.0f,
                     ImGui::GetColorU32(snowfall <= 0.01f ? kMuted : kInk));
        });
        centered(sliderH, [&] {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 4.0f));
            ImGui::SetNextItemWidth(120.0f);
            ImGui::SliderFloat("##snow", &snowfall, 0.0f, 1.0f, "");
            ImGui::PopStyleVar();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                tooltip("Schneefall", snowfall <= 0.01f ? "aus" : nullptr);
            }
        });
        next();
        vSeparator(kToolSize);
        firstTool = true;
        tool("##help", Icon::Help, false, "Steuerung",
             "Rechte Maustaste: drehen  ·  Mittlere: schieben  ·  Mausrad: zoomen\nW A S D: schieben  ·  Q / E: "
             "drehen  ·  R / F: neigen  ·  T: Stil");
        break;
    }
    default: break;
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
}

ImDrawData* Ui::endFrame() {
    ImGui::Render();
    return ImGui::GetDrawData();
}

// ---------------------------------------------------------------------------
// Grundstück zeichnen: Symbol "Garten-Bauplatz" auf den gestrichelten Flächen der Vorschau
// ---------------------------------------------------------------------------
void Ui::drawPreviewSlots(const BuildTools& tools, const Camera& camera, float windowW, float windowH) {
    const glm::mat4 viewProj = cameraProjection(camera, windowW / windowH) * cameraView(camera);
    ImDrawList* draw = ImGui::GetBackgroundDrawList(); // über der Szene, unter Menü und Fenstern
    const ImU32 black = ImGui::GetColorU32(kBlack);
    const ImU32 paper = ImGui::GetColorU32(rgb(0.98f, 0.95f, 0.89f));
    const ImU32 green = ImGui::GetColorU32(rgb(0.22f, 0.45f, 0.26f));
    for (const LotLayout::GardenSlot& g : tools.previewSlots()) {
        const glm::vec3 world(g.center.x, tools.previewLift() + LotCollection::kLotHeight + 0.1f, g.center.y);
        const glm::vec4 clip = viewProj * glm::vec4(world, 1.0f);
        if (clip.w <= 0.1f) {
            continue;
        }
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (std::abs(ndc.x) > 1.05f || std::abs(ndc.y) > 1.05f) {
            continue;
        }
        const ImVec2 c((ndc.x * 0.5f + 0.5f) * windowW, (ndc.y * 0.5f + 0.5f) * windowH);
        const float d = glm::distance(world, camera.eye);
        const float s = std::clamp(60.0f / d, 0.7f, 1.2f);
        const float r = 15.0f * s;
        // Plakette mit kleiner Tanne (Garten-Symbol)
        draw->AddCircleFilled(ImVec2(c.x + 1.0f, c.y + 2.0f), r, IM_COL32(0, 0, 0, 70), 32);
        draw->AddCircleFilled(c, r, paper, 32);
        draw->AddCircle(c, r, black, 32, 1.6f);
        const float h = r * 0.62f;
        for (int k = 0; k < 3; ++k) { // drei Etagen Zweige
            const float top = c.y - h + k * h * 0.42f;
            const float w = h * (0.32f + 0.2f * k);
            draw->AddTriangleFilled(ImVec2(c.x, top), ImVec2(c.x + w, top + h * 0.62f), ImVec2(c.x - w, top + h * 0.62f),
                                    green);
        }
        draw->AddRectFilled(ImVec2(c.x - r * 0.08f, c.y + h * 0.46f), ImVec2(c.x + r * 0.08f, c.y + h * 0.72f), black);
        // Beschriftung darunter
        const char* label = g.courtyard ? "Hof-Bauplatz" : "Garten-Bauplatz";
        const ImVec2 ts = ImGui::CalcTextSize(label);
        const ImVec2 tp(c.x - ts.x * 0.5f, c.y + r + 4.0f);
        draw->AddRectFilled(ImVec2(tp.x - 6.0f, tp.y - 2.0f), ImVec2(tp.x + ts.x + 6.0f, tp.y + ts.y + 2.0f), black,
                            6.0f);
        draw->AddText(tp, paper, label);
    }
}

// ---------------------------------------------------------------------------
// Garten-Bauplätze: Symbol im Garten, Klick -> Auswahl aus bis zu 3 Anbauten, danach Ausbauen
// ---------------------------------------------------------------------------
void Ui::buildGardenMarkers(BuildTools& tools, LotCollection& lots, const Camera& camera, float windowW,
                            float windowH) {
    if (tools.tool() == Tool::Lot && windowW > 0.0f && windowH > 0.0f) {
        m_gardenLot = 0;
        drawPreviewSlots(tools, camera, windowW, windowH);
        return;
    }
    if (tools.tool() != Tool::None || windowW <= 0.0f || windowH <= 0.0f) {
        m_gardenLot = 0;
        return;
    }
    const glm::mat4 viewProj = cameraProjection(camera, windowW / windowH) * cameraView(camera);
    auto project = [&](glm::vec3 p, ImVec2& out) {
        const glm::vec4 clip = viewProj * glm::vec4(p, 1.0f);
        if (clip.w <= 0.1f) {
            return false;
        }
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (std::abs(ndc.x) > 1.05f || std::abs(ndc.y) > 1.05f) {
            return false;
        }
        out = ImVec2((ndc.x * 0.5f + 0.5f) * windowW, (ndc.y * 0.5f + 0.5f) * windowH);
        return true;
    };

    struct Marker {
        LotCollection::SlotRef ref;
        float distance;
        ImVec2 screen;
        std::optional<GardenAddon> addon;
    };
    std::vector<Marker> markers;
    const float maxDistance = 150.0f;
    for (const LotCollection::SlotRef& ref : lots.allGardenSlots()) {
        const std::optional<GardenAddon> addon = lots.addonAt(ref.lot, ref.slot);
        if (!addon && lots.addonChoices(ref.lot, ref.slot).empty()) {
            continue; // nichts passt hierher
        }
        const glm::vec3 world(ref.shape.center.x, lots.surfaceAt(ref.shape.center).value_or(LotCollection::kLotHeight) + (addon ? 3.6f : 0.9f),
                              ref.shape.center.y);
        const float d = glm::distance(world, camera.eye);
        ImVec2 screen;
        if (d > maxDistance || !project(world, screen) ||
            lots.occluded(camera.eye, world)) { // hinter einem Haus
            continue;
        }
        markers.push_back({ref, d, screen, addon});
    }
    std::sort(markers.begin(), markers.end(), [](const Marker& a, const Marker& b) { return a.distance < b.distance; });
    if (markers.size() > 40) {
        markers.resize(40);
    }

    // Symbole: weiße Plakette mit "+" (frei) oder Akzent-Plakette mit Stufe (bebaut); beim Zeigen/Öffnen Akzent
    const ImU32 white = IM_COL32(255, 255, 255, 255);
    const ImU32 ink = ImGui::GetColorU32(kInk);
    const ImU32 accent = ImGui::GetColorU32(kAccent);
    bool markerHovered = false;
    for (const Marker& m : markers) {
        const float scale = std::clamp(60.0f / m.distance, 0.7f, 1.15f);
        const float r = 14.0f * scale;
        char id[48];
        std::snprintf(id, sizeof(id), "##garden%u_%u", m.ref.lot, m.ref.slot);
        ImGui::SetNextWindowPos(ImVec2(m.screen.x - r - 3.0f, m.screen.y - r - 3.0f));
        ImGui::SetNextWindowSize(ImVec2(2.0f * r + 6.0f, 2.0f * r + 6.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(3.0f, 3.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::Begin(id, nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                         ImGuiWindowFlags_NoBringToFrontOnFocus);
        const bool clicked = ImGui::InvisibleButton("pin", ImVec2(2.0f * r, 2.0f * r));
        const bool hovered = ImGui::IsItemHovered();
        markerHovered = markerHovered || hovered;
        const bool open = m_gardenLot == m.ref.lot && m_gardenSlot == m.ref.slot;
        const bool lit = hovered || open || m.addon.has_value();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 c(m.screen.x, m.screen.y);
        const float rr = hovered || open ? r * 1.1f : r;
        draw->AddCircleFilled(ImVec2(c.x, c.y + 2.0f), rr + 1.5f, IM_COL32(20, 22, 30, 45), 32); // Schatten
        draw->AddCircleFilled(c, rr, lit ? accent : white, 32);
        if (open) {
            draw->AddCircle(c, rr + 3.0f, white, 32, 2.0f);
        }
        const ImU32 fg = lit ? white : ink;
        if (!m.addon) {
            drawIcon(draw, Icon::Plus, c, rr * 1.1f, fg);
        } else {
            char level[4];
            std::snprintf(level, sizeof(level), "%d", m.addon->level);
            if (g_fontBold) {
                ImGui::PushFont(g_fontBold);
            }
            const ImVec2 ts = ImGui::CalcTextSize(level);
            draw->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), fg, level);
            if (g_fontBold) {
                ImGui::PopFont();
            }
        }
        if (hovered && !open) {
            if (m.addon) {
                char text[24];
                std::snprintf(text, sizeof(text), "Stufe %d von %d", m.addon->level, kAddonMaxLevel);
                tooltip(addonInfo(m.addon->kind).name, text);
            } else {
                tooltip("Freier Platz", "Hier kann etwas gebaut werden");
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
        if (clicked) {
            if (open) {
                m_gardenLot = 0;
            } else {
                m_gardenLot = m.ref.lot;
                m_gardenSlot = m.ref.slot;
                tools.clearSelection();
            }
        }
        if (m_gardenLot == m.ref.lot && m_gardenSlot == m.ref.slot) {
            m_gardenX = c.x;
            m_gardenY = c.y;
        }
    }

    // Auswahlfenster neben dem geöffneten Symbol
    if (m_gardenLot == 0) {
        return;
    }
    const std::vector<LotCollection::SlotRef> all = lots.allGardenSlots();
    const auto found = std::find_if(all.begin(), all.end(), [&](const LotCollection::SlotRef& s) {
        return s.lot == m_gardenLot && s.slot == m_gardenSlot;
    });
    if (found == all.end()) {
        m_gardenLot = 0;
        return;
    }
    const LotLayout::GardenSlot& shape = found->shape;
    const std::optional<GardenAddon> addon = lots.addonAt(m_gardenLot, m_gardenSlot);
    const float width = 320.0f;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    // Anker: Mitte des Bauplatzes auf dem Bildschirm (auch wenn das Symbol gerade verdeckt ist)
    {
        ImVec2 anchor;
        const bool built = addon.has_value();
        if (!project(glm::vec3(shape.center.x, lots.surfaceAt(shape.center).value_or(LotCollection::kLotHeight) + (built ? 3.6f : 0.9f), shape.center.y),
                     anchor)) {
            m_gardenLot = 0; // Platz ist aus dem Bild: Fenster schließen
            return;
        }
        m_gardenX = anchor.x;
        m_gardenY = anchor.y;
    }
    // rechts neben dem Symbol; ist dort kein Platz, links daneben
    float x = m_gardenX + 32.0f;
    if (x + width > vp->WorkPos.x + vp->WorkSize.x - 10.0f) {
        x = m_gardenX - 32.0f - width;
    }
    x = std::max(x, vp->WorkPos.x + 10.0f);
    const float y = std::clamp(m_gardenY - 40.0f, vp->WorkPos.y + 10.0f, vp->WorkPos.y + vp->WorkSize.y - kBarHeight - 300.0f);
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 8.0f));
    ImGui::Begin("Garten", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        softShadow(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), ImGui::GetStyle().WindowRounding);
    }
    const bool popupHovered =
        ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    const float inner = width - 32.0f;
    bool close = false;

    // Kopfzeile: Titel fett, darunter grau; Schließen rechts
    auto header = [&](const char* name, const char* sub) {
        const float y0 = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(y0 + 3.0f);
        title(name);
        ImGui::SetCursorPos(ImVec2(ImGui::GetWindowContentRegionMax().x - 30.0f, y0));
        if (iconButton("##close", Icon::Close, false, 30.0f, "Schließen", "oder daneben klicken")) {
            close = true;
        }
        hint(sub);
        ImGui::Spacing();
    };
    // Karte: Name oben, Beschreibung darunter, rechts ein Symbol; ganze Fläche ist der Knopf
    auto card = [&](const char* name, const char* sub, bool primary, Icon icon) {
        const float h = 54.0f;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool pressed = ImGui::InvisibleButton(name, ImVec2(inner, h));
        const bool hov = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImU32 bg = ImGui::GetColorU32(hov ? kHover : kPaperDark);
        ImU32 fg = ink;
        ImU32 fg2 = ImGui::GetColorU32(kMuted);
        if (primary) {
            bg = ImGui::GetColorU32(hov ? kAccentHover : kAccent);
            fg = white;
            fg2 = IM_COL32(255, 255, 255, 215);
        }
        dl->AddRectFilled(p, ImVec2(p.x + inner, p.y + h), bg, 13.0f);
        const float lh = ImGui::GetTextLineHeight();
        const float top = p.y + (h - 2.0f * lh - 2.0f) * 0.5f;
        const float textRight = p.x + inner - 40.0f;
        dl->PushClipRect(p, ImVec2(textRight, p.y + h), true);
        if (g_fontBold) {
            dl->AddText(g_fontBold, g_fontBold->FontSize, ImVec2(p.x + 14.0f, top - 1.0f), fg, name);
        } else {
            dl->AddText(ImVec2(p.x + 14.0f, top), fg, name);
        }
        dl->AddText(ImVec2(p.x + 14.0f, top + lh + 2.0f), fg2, sub);
        dl->PopClipRect();
        drawIcon(dl, icon, ImVec2(p.x + inner - 22.0f, p.y + h * 0.5f), 18.0f, primary ? white : (hov ? accent : fg2));
        if (hov && ImGui::CalcTextSize(sub).x > textRight - p.x - 14.0f && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            tooltip(name, sub); // abgeschnittene Beschreibung ganz zeigen
        }
        return pressed;
    };

    if (!addon) {
        char size[48];
        std::snprintf(size, sizeof(size), "%.0f x %.0f m  ·  Was soll hier entstehen?",
                      2.0f * std::max(shape.halfSize.x, shape.halfSize.y),
                      2.0f * std::min(shape.halfSize.x, shape.halfSize.y));
        header(shape.courtyard ? "Freier Platz im Innenhof" : "Freier Platz im Garten", size);
        for (AddonKind kind : lots.addonChoices(m_gardenLot, m_gardenSlot)) {
            const AddonInfo& info = addonInfo(kind);
            if (card(info.name, info.levels[0], false, Icon::Plus)) {
                lots.buildAddon(m_gardenLot, m_gardenSlot, kind);
            }
        }
    } else {
        const AddonInfo& info = addonInfo(addon->kind);
        char sub[32];
        std::snprintf(sub, sizeof(sub), "Stufe %d von %d", addon->level, kAddonMaxLevel);
        header(info.name, sub);
        // Stufen als Zeitleiste: gefüllte Punkte = gebaut, verbunden durch eine Linie
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float lh = ImGui::GetTextLineHeight();
            ImVec2 prevDot(0.0f, 0.0f);
            for (int i = 0; i < kAddonMaxLevel; ++i) {
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const ImVec2 dot(p.x + 7.0f, p.y + lh * 0.5f);
                if (i > 0) {
                    dl->AddLine(ImVec2(prevDot.x, prevDot.y + 7.0f), ImVec2(dot.x, dot.y - 7.0f),
                                ImGui::GetColorU32(i < addon->level ? kAccent : kHover), 2.0f);
                }
                if (i < addon->level) {
                    dl->AddCircleFilled(dot, 6.0f, accent, 16);
                } else {
                    dl->AddCircle(dot, 6.0f, ImGui::GetColorU32(kHover), 16, 2.0f);
                }
                prevDot = dot;
                ImGui::SetCursorScreenPos(ImVec2(p.x + 22.0f, p.y));
                ImGui::PushStyleColor(ImGuiCol_Text, i < addon->level ? kInk : kMuted);
                ImGui::TextUnformatted(info.levels[i]);
                ImGui::PopStyleColor();
            }
        }
        ImGui::Spacing();
        if (addon->level < kAddonMaxLevel) {
            char label[32];
            std::snprintf(label, sizeof(label), "Ausbauen zu Stufe %d", addon->level + 1);
            if (card(label, info.levels[addon->level], true, Icon::Up)) {
                lots.upgradeAddon(m_gardenLot, m_gardenSlot);
            }
        }
        if (card("Abreißen", "Platz wird wieder Garten", false, Icon::Trash)) {
            lots.removeAddon(m_gardenLot, m_gardenSlot);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    // Klick daneben (nicht ins Fenster, nicht auf ein Garten-Symbol) schließt das Fenster
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !popupHovered && !markerHovered) {
        close = true;
    }
    if (close) {
        m_gardenLot = 0;
    }
}


// ---------------------------------------------------------------------------
// Einsätze: Symbol über jedem Einsatzort (Tooltip mit Stand), Reichweite der ausgewählten Wache
// ---------------------------------------------------------------------------
void Ui::drawEmergencies(const BuildTools& tools, const LotCollection& lots, const Camera& camera, float windowW,
                         float windowH) {
    if (!m_emergency || windowW <= 0.0f || windowH <= 0.0f) {
        return;
    }
    (void)lots;
    const glm::mat4 viewProj = cameraProjection(camera, windowW / windowH) * cameraView(camera);
    auto project = [&](glm::vec3 p, ImVec2& out, bool strict) {
        const glm::vec4 clip = viewProj * glm::vec4(p, 1.0f);
        if (clip.w <= 0.1f) {
            return false;
        }
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (strict && (std::abs(ndc.x) > 1.05f || std::abs(ndc.y) > 1.05f)) {
            return false;
        }
        out = ImVec2((ndc.x * 0.5f + 0.5f) * windowW, (ndc.y * 0.5f + 0.5f) * windowH);
        return true;
    };
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    auto serviceColor = [](Service s, float a) {
        return s == Service::Fire    ? ImGui::GetColorU32(rgb(0.86f, 0.18f, 0.12f, a))
               : s == Service::Medic ? ImGui::GetColorU32(rgb(0.15f, 0.62f, 0.38f, a))
                                     : ImGui::GetColorU32(rgb(0.16f, 0.36f, 0.82f, a));
    };

    // Reichweite der ausgewählten Wache: halbdurchsichtige Fläche am Boden mit kräftigem Rand
    if (tools.selected()) {
        if (const StationInfo* st = m_emergency->station(tools.selected()->lot)) {
            constexpr int kSeg = 96;
            std::vector<ImVec2> ring;
            bool all = true;
            for (int k = 0; k < kSeg; ++k) {
                const float a = glm::two_pi<float>() * static_cast<float>(k) / static_cast<float>(kSeg);
                const glm::vec3 p(st->position.x + std::cos(a) * st->radius, st->baseY + 0.3f,
                                  st->position.y + std::sin(a) * st->radius);
                ImVec2 s;
                if (project(p, s, false)) {
                    ring.push_back(s);
                } else {
                    all = false;
                    ring.push_back(ImVec2(-1e5f, -1e5f));
                }
            }
            if (all) {
                draw->AddConvexPolyFilled(ring.data(), kSeg, serviceColor(st->service, 0.16f));
            }
            for (int k = 0; k < kSeg; ++k) {
                const ImVec2 a = ring[static_cast<size_t>(k)];
                const ImVec2 b = ring[static_cast<size_t>((k + 1) % kSeg)];
                if (a.x > -1e4f && b.x > -1e4f && (k / 3) % 2 == 0) { // gestrichelt
                    draw->AddLine(a, b, serviceColor(st->service, 0.9f), 3.0f);
                }
            }
            ImVec2 c;
            if (project(glm::vec3(st->position.x, st->baseY + 0.3f, st->position.y), c, true)) {
                draw->AddCircleFilled(c, 5.0f, serviceColor(st->service, 0.95f), 16);
            }
        }
    }

    // Einsatzorte
    const ImU32 paper = ImGui::GetColorU32(rgb(0.98f, 0.97f, 0.95f));
    const ImU32 ink = ImGui::GetColorU32(kBlack);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float t = static_cast<float>(ImGui::GetTime());
    for (const EventMarker& m : m_emergency->markers()) {
        ImVec2 c;
        const float d = glm::distance(m.position, camera.eye);
        if (d > 450.0f || !project(m.position, c, true)) {
            continue;
        }
        const float s = std::clamp(80.0f / d, 0.65f, 1.25f);
        const float r = 15.0f * s;
        const bool fire = m.kind == EventKind::HouseFire || m.kind == EventKind::ChimneyFire;
        const bool medic = m.kind == EventKind::Medical || m.kind == EventKind::IceFall;
        const Service svc = fire ? Service::Fire : medic ? Service::Medic : m.kind == EventKind::CarCrash ? Service::Fire : Service::Police;
        // pulsierender Ring, damit man den Einsatz in der Stadt findet
        const float pulse = std::fmod(t * 0.8f, 1.0f);
        draw->AddCircle(c, r * (1.0f + pulse * 0.9f), serviceColor(svc, 0.7f * (1.0f - pulse)), 32, 2.5f);
        draw->AddCircleFilled(ImVec2(c.x + 1.0f, c.y + 2.0f), r, IM_COL32(0, 0, 0, 70), 32);
        draw->AddCircleFilled(c, r, m.unreachable ? ImGui::GetColorU32(rgb(0.85f, 0.84f, 0.82f)) : paper, 32);
        draw->AddCircle(c, r, serviceColor(svc, 1.0f), 32, 2.2f);
        if (m.kind == EventKind::CarCrash) {
            // Warndreieck mit Ausrufezeichen
            const float h = r * 0.62f;
            draw->AddTriangleFilled(ImVec2(c.x, c.y - h), ImVec2(c.x + h * 1.05f, c.y + h * 0.75f),
                                    ImVec2(c.x - h * 1.05f, c.y + h * 0.75f), serviceColor(Service::Fire, 1.0f));
            draw->AddRectFilled(ImVec2(c.x - 1.4f * s, c.y - h * 0.35f), ImVec2(c.x + 1.4f * s, c.y + h * 0.3f), paper);
            draw->AddCircleFilled(ImVec2(c.x, c.y + h * 0.52f), 1.6f * s, paper, 8);
        } else {
            const Icon icon = fire ? Icon::Fire : medic ? Icon::Hospital : Icon::Police;
            drawIcon(draw, icon, c, r * 1.15f, serviceColor(svc, 1.0f));
        }
        if (m.unreachable) { // kleines rotes Ausrufezeichen: keine Wache in Reichweite
            const ImVec2 b(c.x + r * 0.8f, c.y - r * 0.8f);
            draw->AddCircleFilled(b, 6.5f * s, ImGui::GetColorU32(rgb(0.86f, 0.18f, 0.12f)), 16);
            draw->AddRectFilled(ImVec2(b.x - 1.1f * s, b.y - 3.8f * s), ImVec2(b.x + 1.1f * s, b.y + 1.0f * s), paper);
            draw->AddCircleFilled(ImVec2(b.x, b.y + 2.8f * s), 1.2f * s, paper, 8);
        }
        const float dx = mouse.x - c.x;
        const float dy = mouse.y - c.y;
        if (dx * dx + dy * dy < r * r && !ImGui::GetIO().WantCaptureMouse) {
            tooltip(eventName(m.kind), m.status.empty() ? "Einsatz läuft" : m.status.c_str());
        }
        (void)ink;
    }
}

} // namespace tt
