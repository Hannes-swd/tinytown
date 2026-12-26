#include "ui/Ui.h"

#include "city/HouseLayout.h"
#include "city/HouseStyle.h"
#include "city/Lots.h"
#include "city/RoadNetwork.h"
#include "game/BuildTools.h"
#include "game/CityStats.h"
#include "game/Trade.h"
#include "game/Districts.h"
#include "game/Budget.h"
#include "game/DayNight.h"
#include "game/Emergency.h"
#include "game/SaveGame.h"
#include "game/Traffic.h"
#include "game/Utilities.h"
#include "render/RenderTypes.h"
#include "render/VkCheck.h"
#include "render/VulkanContext.h"
#include "ui/Icons.h"
#include "audio/Audio.h"

#include <SDL3/SDL.h>
#include <glm/gtc/constants.hpp>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <cmath>
#include "game/Transit.h"
#include "game/Railway.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace tt {

namespace {

// Platz, den Leiste + aufgeklappte Werkzeugreihe unten höchstens brauchen
constexpr float kBarHeight = 150.0f;
constexpr float kTopGap = 70.0f;    // Fenster beginnen unter der Leiste oben
constexpr float kBottomGap = 96.0f; // und enden über der Leiste unten
constexpr float kCatSize = 48.0f;  // Kategorie-Knopf in der Leiste
constexpr float kToolSize = 44.0f; // Werkzeug-Knopf in der aufgeklappten Reihe
ImFont* g_fontBold = nullptr;
ImFont* g_fontTitle = nullptr;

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
const ImVec4 kPaper = rgb(0.985f, 0.98f, 0.975f, 1.0f);  // Fensterfläche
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
    if (pressed) {
        playSfx(Sfx::Click);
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

// ---- Stadtwerte ----
Icon factorIcon(Factor f) {
    switch (f) {
    case Factor::Safety: return Icon::Police;
    case Factor::Fire: return Icon::Fire;
    case Factor::Health: return Icon::Hospital;
    case Factor::Clean: return Icon::Clean;
    case Factor::Supply: return Icon::Bolt;
    case Factor::Education: return Icon::School;
    case Factor::Culture: return Icon::Museum;
    case Factor::Nature: return Icon::TreeRound;
    case Factor::Leisure: return Icon::Leisure;
    case Factor::Quiet: return Icon::Noise;
    case Factor::Jobs: return Icon::Work;
    case Factor::Transit: return Icon::Bus;
    default: return Icon::Help;
    }
}

Icon statMapIcon(StatMap m) {
    if (m == StatMap::LandValue) {
        return Icon::Coin;
    }
    if (m == StatMap::Jam) {
        return Icon::Street;
    }
    if (m == StatMap::Happiness) {
        return Icon::Smile;
    }
    const Factor f = statMapFactor(m);
    return f == Factor::Count ? Icon::Map : factorIcon(f);
}

// Geld: Kasse für die Knöpfe im Hausfenster (Ui::setCityStats)
const CityStats* g_budget = nullptr;
std::string g_moneyFlash; // "Nicht genug Geld ..." kurz unter der Stadtkasse
double g_moneyFlashTime = -100.0;
// Reicht das Geld? Sonst Hinweis zeigen und false
bool pay(double cost) {
    if (!g_budget || g_budget->canAfford(cost)) {
        return true;
    }
    g_moneyFlash = "Nicht genug Geld: kostet " + euro(cost * buildPriceFactor());
    g_moneyFlashTime = ImGui::GetTime();
    return false;
}
// " · 1.240 €" für Beschriftungen (Sandkasten: nichts)
std::string costSuffix(double cost, bool approx = false) {
    if (!g_budget || g_budget->sandbox() || cost < 0.5) {
        return {};
    }
    return std::string("  \xc2\xb7  ") + (approx ? "ca. " : "") + euro(cost * buildPriceFactor());
}

// Farbe eines Werts 0..1: rot - gelb - grün (wie die Karte im Shader)
ImVec4 valueColor(float v, float a = 1.0f) {
    v = std::clamp(v, 0.0f, 1.0f);
    const glm::vec3 bad(0.86f, 0.20f, 0.14f);
    const glm::vec3 mid(0.98f, 0.80f, 0.22f);
    const glm::vec3 good(0.22f, 0.74f, 0.34f);
    const glm::vec3 c = v < 0.5f ? glm::mix(bad, mid, v * 2.0f) : glm::mix(mid, good, (v - 0.5f) * 2.0f);
    return rgb(c.r, c.g, c.b, a);
}

const char* moodWord(float h) {
    return h >= 0.8f ? "Begeistert" : h >= 0.65f ? "Glücklich" : h >= 0.5f ? "Zufrieden" : h >= 0.35f ? "Geht so" : "Unglücklich";
}

// 12345 -> "12.345"
std::string groupDigits(long long v) {
    const bool neg = v < 0;
    std::string s = std::to_string(neg ? -v : v);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) {
        s.insert(static_cast<size_t>(i), ".");
    }
    return neg ? "-" + s : s;
}

} // namespace

Ui::Ui(SDL_Window* window, VulkanContext& ctx, VkFormat depthFormat) : m_ctx(ctx) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // keine imgui.ini anlegen

    loadFonts(1.0f);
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

// Schriften in der Pixelgröße der eingestellten UI-Größe bauen (scharf), angezeigt in logischer Größe
void Ui::loadFonts(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    // Schrift: Segoe UI (Windows) normal + halbfett für Überschriften, sonst eingebaute Schrift
    const char* fontPath = "C:/Windows/Fonts/segoeui.ttf";
    const char* boldPath = "C:/Windows/Fonts/seguisb.ttf";
    // Latein-1 (Umlaute) + Gedankenstrich/Anführungszeichen + Euro-Zeichen + Multiplikation/Unendlich
    static const ImWchar kRanges[] = {0x0020, 0x00FF, 0x2013, 0x201E, 0x2022, 0x2022, 0x20AC, 0x20AC, 0x2212, 0x2212, 0x221E, 0x221E, 0};
    if (std::filesystem::exists(fontPath)) {
        io.Fonts->AddFontFromFileTTF(fontPath, 18.0f * scale, nullptr, kRanges);
    } else {
        io.Fonts->AddFontDefault();
    }
    g_fontBold = nullptr;
    g_fontTitle = nullptr;
    if (std::filesystem::exists(boldPath)) {
        g_fontBold = io.Fonts->AddFontFromFileTTF(boldPath, 19.0f * scale, nullptr, kRanges);
        g_fontTitle = io.Fonts->AddFontFromFileTTF(boldPath, 76.0f * scale, nullptr, kRanges); // Titel im Hauptmenü
    }
    io.FontGlobalScale = 1.0f / scale;
    m_fontScale = scale;
}

void Ui::setUiScale(float scale) { m_uiScale = std::clamp(scale, 0.75f, 1.6f); }

bool Ui::processEvent(const SDL_Event& event) {
    if (m_uiScale != 1.0f) { // Oberfläche vergrößert: Mauskoordinaten in logische Punkte umrechnen
        SDL_Event e = event;
        const float k = 1.0f / m_uiScale;
        if (e.type == SDL_EVENT_MOUSE_MOTION) {
            e.motion.x *= k;
            e.motion.y *= k;
        } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
            e.button.x *= k;
            e.button.y *= k;
        } else if (e.type == SDL_EVENT_MOUSE_WHEEL) {
            e.wheel.mouse_x *= k;
            e.wheel.mouse_y *= k;
        }
        ImGui_ImplSDL3_ProcessEvent(&e);
    } else {
        ImGui_ImplSDL3_ProcessEvent(&event);
    }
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
    if (m_uiScale != m_fontScale) { // UI-Größe geändert: Schrift neu bauen
        vkDeviceWaitIdle(m_ctx.device());
        loadFonts(m_uiScale);
        ImGui_ImplVulkan_DestroyFontsTexture();
        ImGui_ImplVulkan_CreateFontsTexture();
    }
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    if (m_uiScale != 1.0f) { // logische Fläche kleiner, Grafikkarte zeichnet sie auf das ganze Fenster
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize.x /= m_uiScale;
        io.DisplaySize.y /= m_uiScale;
        io.DisplayFramebufferScale.x *= m_uiScale;
        io.DisplayFramebufferScale.y *= m_uiScale;
        float mx = 0.0f, my = 0.0f;
        if (SDL_GetMouseFocus()) {
            SDL_GetMouseState(&mx, &my);
            io.AddMousePosEvent(mx / m_uiScale, my / m_uiScale);
        }
    }
    ImGui::NewFrame();
}

ImFont* uiBoldFont() { return g_fontBold; }
ImFont* uiTitleFont() { return g_fontTitle; }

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
    if (pressed) {
        playSfx(Sfx::Click);
    }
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
            if (step != 0 && (step < 0 || pay(1.0))) {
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
    const double footprint = 4.0 * hit->halfSize.x * hit->halfSize.y;
    const double floorCost = footprint * housePricePerSquareMeter(hit->type);
    const std::string upTip = "Aufstocken" + costSuffix(floorCost, true);
    const int step = stepperRow("floors", "Geschosse", value, hit->floors > std::max(stage.minFloors, 1),
                                hit->floors < stage.maxFloors, "Abtragen (halber Wert zurück)", upTip.c_str());
    if (step != 0 && (step < 0 || pay(floorCost))) {
        lots.changeFloors(ref.lot, ref.house, step);
    }

    // Nächste Stufen: der Spieler wählt den Weg
    ImGui::Spacing();
    const std::vector<BuildingType> nextStages = lots.nextStages(ref.lot, ref.house); // Blöcke: ohne Hochhaus
    if (nextStages.empty()) {
        hint("Höchste Stufe erreicht");
    } else {
        label("Ausbauen zu");
        for (BuildingType next : nextStages) {
            ImGui::PushID(static_cast<int>(next));
            const double upCost = footprint * std::max(1, hit->floors) *
                                  std::max(0.5, housePricePerSquareMeter(next) - housePricePerSquareMeter(hit->type));
            const std::string text = buildingTypeName(next) + costSuffix(upCost, true);
            if (cardButton("##next", toIm(buildingTypeColor(next)), text.c_str()) && pay(upCost)) {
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
    // Blöcke des Blockrands sind freie Baukörper: nur Walm-, Mansard- und Flachdach, kein First
    const bool freeBlock = LotCollection::isBlock(ref.house);
    {
        Row row;
        for (const Kind& k : kinds) {
            if (freeBlock && (k.kind == static_cast<int>(RoofKind::GableEaves) || k.kind == kRoofStepped)) {
                continue;
            }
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
    if (!flat && r.kind != kRoofStepped && !freeBlock) {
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
        const double rebuildCost = 4.0 * hit->halfSize.x * hit->halfSize.y * std::max(1, hit->floors) * housePricePerSquareMeter(hit->type);
        const std::string rebuildText = "Jetzt wieder aufbauen" + costSuffix(rebuildCost, true);
        if (cardButton("##rebuild", kAccent, rebuildText.c_str()) && pay(rebuildCost)) {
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
        // Werke: Leistung, Auslastung, Anschluss
        const char* plantHint = nullptr;
        if (const PlantInfo* pl = m_utilities ? m_utilities->plant(ref.lot) : nullptr) {
            if (pl->service == UtilityService::Waste) {
                std::snprintf(buf, sizeof(buf), "%.0f m", pl->radius);
                flowChip("##r", Icon::Area, buf, "Umkreis der Müllabfuhr (Kreis am Boden). Ausbauen vergrößert ihn.");
                std::snprintf(buf, sizeof(buf), "%d / %d frei", pl->capacity - std::min(pl->used, pl->capacity), pl->capacity);
                flowChip("##v", Icon::Recycle, buf, "Müllwagen (mehr durch Ausbauen und größere Fläche)");
                std::snprintf(buf, sizeof(buf), "%d Häuser", pl->houses);
                flowChip("##hs", Icon::House, buf, "Häuser im Umkreis");
            } else {
                const bool power = pl->service == UtilityService::Power;
                std::snprintf(buf, sizeof(buf), "%d Haushalte", pl->capacity);
                flowChip("##cap", power ? Icon::Bolt : Icon::Drop, buf,
                         power ? "Leistung dieses Kraftwerks" : "Leistung dieses Wasserwerks");
                if (pl->connected) {
                    std::snprintf(buf, sizeof(buf), "Netz: %d / %d", std::min(pl->networkDemand, pl->networkCapacity),
                                  pl->networkCapacity);
                    flowChip("##net", power ? Icon::PowerLine : Icon::WaterPipe, buf,
                             "Bedarf der Häuser an diesem Leitungsnetz / Leistung aller Werke daran");
                    if (pl->networkDemand > pl->networkCapacity) {
                        plantHint = "Zu wenig Leistung: ausbauen oder ein weiteres Werk ans Netz";
                    }
                } else {
                    plantHint = power ? "Nicht angeschlossen: Stromleitung auf die Straße vor dem Werk legen"
                                      : "Nicht angeschlossen: Wasserleitung auf die Straße vor dem Werk legen";
                }
            }
        }
        if (plantHint) {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, rgb(0.78f, 0.22f, 0.16f));
            ImGui::TextWrapped("%s", plantHint);
            ImGui::PopStyleColor();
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
        // Nur Ausbauen (Zurückbauen gibt es nicht); feste Position, damit der Knopf auf der Zeile sitzt
        ImGui::SetCursorPos(ImVec2(right - bs, rowY));
        const double civicUp = civicPrice(civicLot->civic, level + 1, 0.0f) - civicPrice(civicLot->civic, level, 0.0f);
        const std::string upName = "Ausbauen" + costSuffix(civicUp);
        if (iconButton("##up", Icon::Up, level < kCivicMaxLevel, bs, upName.c_str(),
                       level < kCivicMaxLevel ? info.levels[level] : "Höchste Stufe erreicht", false,
                       level < kCivicMaxLevel) &&
            pay(civicUp)) {
            lots.setCivicLevel(ref.lot, level + 1, tools.roads());
        }
        ImGui::Spacing();
        if (utilityOf(civicLot->civic) == UtilityService::None && !isPark(civicLot->civic)) {
            hint("Hof: Garten-Symbol anklicken = Anbau");
        }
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
    // Versorgung des Hauses
    if (const HouseSupply* sup = m_utilities ? m_utilities->house(ref.lot, ref.house) : nullptr) {
        flowChip("##pw", Icon::Bolt, sup->power ? "Strom" : "Kein Strom",
                 sup->power        ? "Hat Strom"
                 : sup->powerReach ? "Stromleitung in Reichweite, aber die Kraftwerke am Netz sind ausgelastet"
                                   : "Keine Stromleitung bis 40 m: nachts dunkel, wächst nicht");
        flowChip("##wt", Icon::Drop, sup->water ? "Wasser" : "Kein Wasser",
                 sup->water        ? "Hat Wasser"
                 : sup->waterReach ? "Wasserleitung in Reichweite, aber die Wasserwerke am Netz sind ausgelastet"
                                   : "Keine Wasserleitung bis 40 m: wächst nicht");
        std::snprintf(buf, sizeof(buf), "Tonne %d %%", static_cast<int>(std::min(sup->garbage, 3.0f) * 100.0f));
        flowChip("##gb", Icon::Trash, buf,
                 sup->wasteService ? "Müllhof in Reichweite: der Müllwagen kommt, wenn die Tonne voll wird"
                                   : "Kein Müllhof in Reichweite: über 100 % wächst ein Müllberg vor dem Haus");
    }
    // Einwohner und Zufriedenheit, darunter die zehn Werte als farbige Symbole (Tooltip = Grund)
    if (const HouseStats* st = m_stats ? m_stats->house(ref.lot, ref.house) : nullptr) {
        std::snprintf(buf, sizeof(buf), "%d / %d", st->residents, st->capacity);
        {
            std::string tip = "Wohnen hier / Platz";
            if (st->shop) {
                tip += " (der Laden im Erdgeschoss zählt nicht)";
            }
            const int free = st->capacity - st->residents;
            tip += free > 0 ? "\n" + std::to_string(free) + " Plätze frei: Familien von außerhalb ziehen ein, wenn es ihnen hier gefällt"
                            : "\nVoll";
            tip += st->happiness < 0.42f ? "\nUnzufrieden: Familien ziehen weg" : "\nZufrieden: die Leute bleiben";
            if (st->incoming > 0) {
                tip += "\nUmzugswagen kommt: " + std::to_string(st->incoming) + " ziehen ein";
            }
            if (st->outgoing > 0) {
                tip += "\nUmzugswagen kommt: " + std::to_string(st->outgoing) + " ziehen aus";
            }
            tip += "\nLicht brennt nur in bewohnten Zimmern";
            flowChip("##ew", st->incoming + st->outgoing > 0 ? Icon::Van : Icon::People, buf, tip.c_str());
        }
        if (st->jobs > 0) {
            std::snprintf(buf, sizeof(buf), "%d Stellen", st->jobs);
            flowChip("##jb", Icon::Work, buf, st->shop ? "Arbeitsplätze im Laden und in den Büros" : "Arbeitsplätze in den Büros");
        }
        std::snprintf(buf, sizeof(buf), "%s %d %%", moodWord(st->happiness), static_cast<int>(std::lround(st->happiness * 100.0f)));
        flowChip("##hp", st->happiness >= 0.5f ? Icon::Smile : Icon::Frown, buf,
                 "Zufriedenheit aus den Werten darunter\nAb 30 % wächst das Haus von selbst, je glücklicher desto öfter");
        ImGui::Spacing();
        const float avail = right - ImGui::GetCursorPosX();
        const float size = std::min(29.0f, (avail - 3.0f * (kFactors - 1)) / kFactors);
        const float gap = std::max(2.0f, (avail - size * kFactors) / (kFactors - 1));
        for (int i = 0; i < kFactors; ++i) {
            if (i > 0) {
                ImGui::SameLine(0.0f, gap);
            }
            const float v = st->factors[static_cast<size_t>(i)];
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::PushID(i);
            ImGui::InvisibleButton("##fac", ImVec2(size, size));
            ImGui::PopID();
            ImDrawList* d = ImGui::GetWindowDrawList();
            const ImVec2 c(p.x + size * 0.5f, p.y + size * 0.5f);
            d->AddCircleFilled(c, size * 0.5f, ImGui::GetColorU32(valueColor(v, 0.28f)), 24);
            d->AddCircle(c, size * 0.5f - 1.0f, ImGui::GetColorU32(valueColor(v)), 24, 2.0f);
            drawIcon(d, factorIcon(static_cast<Factor>(i)), c, size * 0.58f, ImGui::GetColorU32(kInk));
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                char tt[64];
                std::snprintf(tt, sizeof(tt), "%s %d %%", factorName(static_cast<Factor>(i)), static_cast<int>(std::lround(v * 100.0f)));
                tooltip(tt, st->reasons[static_cast<size_t>(i)].c_str());
            }
        }
    }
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
    if (m_housePageRequest >= 0 && m_housePageRequest < PageCount) {
        page = m_housePageRequest; // Test-Schalter --housepage
        m_housePageRequest = -1;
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
    // Blöcke des Blockrands lassen sich nicht formen: Seite "Form" fällt weg
    const bool freeBlock = LotCollection::isBlock(ref.house);
    std::vector<int> shown;
    for (int i = 0; i < PageCount; ++i) {
        if (!(freeBlock && i == PageForm)) {
            shown.push_back(i);
        }
    }
    if (std::find(shown.begin(), shown.end(), page) == shown.end()) {
        page = PageUpgrade;
    }
    {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float inner = right - ImGui::GetCursorPosX();
        const float h = 46.0f;
        const float segW = inner / static_cast<float>(shown.size());
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(p0, ImVec2(p0.x + inner, p0.y + h), ImGui::GetColorU32(kPaperDark), 13.0f);
        for (size_t slot = 0; slot < shown.size(); ++slot) {
            const int i = shown[slot];
            const ImVec2 a(p0.x + segW * static_cast<float>(slot), p0.y);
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
    if (pressed) {
        playSfx(Sfx::Click);
    }
    return pressed;
}

// Häkchen mit Beschriftung (abgerundete Fläche). true = angeklickt
bool checkPill(const char* id, const char* text, bool on, float h, const char* tip, const char* detail, bool enabled = true) {
    const float box = 18.0f;
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float w = 12.0f + box + 8.0f + ts.x + 14.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h)) && enabled;
    const bool hov = ImGui::IsItemHovered() && enabled;
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(hov ? kHover : kPaperDark), h * 0.3f);
    const ImVec2 b(p.x + 12.0f, p.y + (h - box) * 0.5f);
    const ImVec2 b2(b.x + box, b.y + box);
    if (on && enabled) {
        d->AddRectFilled(b, b2, ImGui::GetColorU32(kAccent), 5.0f);
        const ImVec2 tick[3] = {{b.x + 4.0f, b.y + 9.5f}, {b.x + 7.6f, b.y + 13.0f}, {b.x + 14.0f, b.y + 5.5f}};
        d->AddPolyline(tick, 3, IM_COL32(255, 255, 255, 255), 0, 2.2f);
    } else {
        d->AddRectFilled(b, b2, ImGui::GetColorU32(kPaper), 5.0f);
        d->AddRect(b, b2, ImGui::GetColorU32(rgb(0.70f, 0.70f, 0.73f)), 5.0f, 0, 1.5f);
    }
    d->AddText(ImVec2(b2.x + 8.0f, p.y + (h - ts.y) * 0.5f),
               ImGui::GetColorU32(enabled ? kInk : rgb(0.70f, 0.70f, 0.73f)), text);
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        tooltip(tip, detail);
    }
    if (pressed) {
        playSfx(Sfx::Click);
    }
    return pressed;
}

struct DropItem {
    int value;
    std::string text;
    const char* note = nullptr; // klein und grau rechts daneben
};
int g_openDrop = 0; // Test: diese Auswahlliste offen zeigen (1 = Spuren, 2 = Tempo)

// Auswahlliste: "Name  Wert v", öffnet sich nach oben bzw. unten, je nach Platz. true = neuer Wert gewählt
bool dropPill(const char* id, const char* name, const std::string& shown, const std::vector<DropItem>& items, int& value,
              float h, const char* tip, const char* detail, bool enabled = true, int testId = -1) {
    ImGui::PushID(id);
    const ImVec2 ns = ImGui::CalcTextSize(name);
    float widest = ImGui::CalcTextSize(shown.c_str()).x;
    const float vw = widest;
    const float w = 14.0f + ns.x + 8.0f + vw + 10.0f + 10.0f + 13.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool open = ImGui::IsPopupOpen("##list");
    const bool pressed = ImGui::InvisibleButton("##drop", ImVec2(w, h)) && enabled;
    const bool hov = ImGui::IsItemHovered() && enabled;
    if (tip && !open && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        tooltip(tip, detail);
    }
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(open ? kAccentSoft : hov ? kHover : kPaperDark), h * 0.3f);
    const float ty = p.y + (h - ns.y) * 0.5f;
    d->AddText(ImVec2(p.x + 14.0f, ty), ImGui::GetColorU32(kMuted), name);
    d->AddText(ImVec2(p.x + 14.0f + ns.x + 8.0f, ty), ImGui::GetColorU32(enabled ? kInk : kMuted), shown.c_str());
    if (enabled) {
        const ImVec2 c(p.x + w - 18.0f, p.y + h * 0.5f);
        const float up = open ? -1.0f : 1.0f;
        const ImVec2 arrow[3] = {{c.x - 4.5f, c.y - 2.2f * up}, {c.x, c.y + 2.6f * up}, {c.x + 4.5f, c.y - 2.2f * up}};
        d->AddPolyline(arrow, 3, ImGui::GetColorU32(kInk), 0, 1.8f);
    }
    if (pressed || (testId > 0 && g_openDrop == testId && !open)) {
        playSfx(Sfx::Click);
        ImGui::OpenPopup("##list");
    }
    bool changed = false;
    const float rowH = 34.0f;
    const float listH = rowH * static_cast<float>(items.size()) + 12.0f;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const bool above = p.y + h + 6.0f + listH > vp->WorkPos.y + vp->WorkSize.y;
    ImGui::SetNextWindowPos(ImVec2(p.x, above ? p.y - 6.0f : p.y + h + 6.0f), ImGuiCond_Always, ImVec2(0.0f, above ? 1.0f : 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 14.0f);
    if (ImGui::BeginPopup("##list", ImGuiWindowFlags_NoMove)) {
        float rowW = w - 12.0f;
        for (const DropItem& it : items) {
            const float note = it.note ? ImGui::CalcTextSize(it.note).x + 18.0f : 0.0f;
            rowW = std::max(rowW, 12.0f + ImGui::CalcTextSize(it.text.c_str()).x + note + 40.0f);
        }
        ImDrawList* pd = ImGui::GetWindowDrawList();
        for (size_t i = 0; i < items.size(); ++i) {
            const DropItem& it = items[i];
            const ImVec2 q = ImGui::GetCursorScreenPos();
            ImGui::PushID(static_cast<int>(i));
            const bool pick = ImGui::InvisibleButton("##row", ImVec2(rowW, rowH));
            const bool over = ImGui::IsItemHovered();
            ImGui::PopID();
            const bool sel = it.value == value;
            if (over || sel) {
                pd->AddRectFilled(q, ImVec2(q.x + rowW, q.y + rowH), ImGui::GetColorU32(sel ? kAccentSoft : kPaperDark), 9.0f);
            }
            const float y = q.y + (rowH - ImGui::GetTextLineHeight()) * 0.5f;
            pd->AddText(ImVec2(q.x + 12.0f, y), ImGui::GetColorU32(kInk), it.text.c_str());
            if (it.note) {
                pd->AddText(ImVec2(q.x + 12.0f + ImGui::CalcTextSize(it.text.c_str()).x + 12.0f, y), ImGui::GetColorU32(kMuted), it.note);
            }
            if (sel) {
                const ImVec2 c(q.x + rowW - 20.0f, q.y + rowH * 0.5f);
                const ImVec2 tick[3] = {{c.x - 5.0f, c.y}, {c.x - 1.4f, c.y + 3.6f}, {c.x + 5.0f, c.y - 4.0f}};
                pd->AddPolyline(tick, 3, ImGui::GetColorU32(kAccent), 0, 2.2f);
            }
            if (pick) {
                changed = value != it.value;
                value = it.value;
                playSfx(Sfx::Click);
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
    ImGui::PopID();
    return changed;
}

// Spuren: je Richtung bzw. bei Einbahnstraßen alle zusammen
bool laneDrop(RoadType type, bool oneWay, int& lanes, float h) {
    std::vector<DropItem> items;
    for (int n = 1; n <= maxLanes(type); ++n) {
        items.push_back({n, std::to_string(n), oneWay ? "in Fahrtrichtung" : "je Richtung"});
    }
    return dropPill("lanes", "Spuren", std::to_string(lanes), items, lanes, h, oneWay ? "Spuren in Fahrtrichtung" : "Spuren je Richtung",
                    maxLanes(type) > 1 ? "Mehr Spuren machen die Straße breiter und teurer" : "Gassen haben nur eine Spur",
                    maxLanes(type) > 1, 1);
}

// Tempo: automatisch nach Art der Straße oder fest
bool speedDrop(RoadType type, int& kmh, float h) {
    static std::string autoNote;
    autoNote = std::to_string(autoSpeed(type)) + " km/h";
    std::vector<DropItem> items = {{0, "Automatisch", autoNote.c_str()}};
    for (const int v : {20, 30, 40, 50, 70}) {
        items.push_back({v, std::to_string(v) + " km/h"});
    }
    const std::string shown = kmh == 0 ? "Auto (" + std::to_string(autoSpeed(type)) + ")" : std::to_string(kmh);
    return dropPill("speed", "Tempo", shown, items, kmh, h, "Höchstgeschwindigkeit",
                    "Automatisch: Gasse 20, Straße 40, Hauptstraße 50 km/h\nIn Stadtteilen mit Tempo 30 gilt höchstens 30", true, 2);
}

} // namespace

void Ui::debugOpenDrop(int which) { g_openDrop = which; }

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
        if (isCarRoad(edge->type)) {
            constexpr float kPill = 38.0f;
            Row row;
            row.gap = 6.0f;
            int lanes = RoadNetwork::lanesPerDirection(*edge);
            int kmh = edge->speed;
            const RoadType type = edge->type;
            const bool walk = edge->sidewalk > 0.0f;
            const bool oneWay = edge->oneWay;
            row.next();
            const bool newLanes = laneDrop(type, oneWay, lanes, kPill);
            row.next();
            const bool newSpeed = speedDrop(type, kmh, kPill);
            ImGui::Spacing();
            Row checks;
            checks.gap = 6.0f;
            checks.next();
            const bool flipWalk = checkPill("##walk", "Gehweg", walk, kPill, "Gehweg an beiden Seiten",
                                            "Die Straße wird breiter; Grundstücke daneben werden zurückgeschnitten");
            checks.next();
            const bool flipOneWay = checkPill("##oneway", "Einbahn", oneWay, kPill, "Einbahnstraße", "Autos fahren nur noch in eine Richtung");
            checks.next();
            const bool flipDir = panelButton("##reverse", Icon::Reverse, false, "Richtung umdrehen",
                                             "Autos fahren danach andersherum", oneWay, kPill);
            // Erst am Ende ändern: edge zeigt danach evtl. auf eine andere Breite
            if (newLanes) {
                tools.setSelectedRoadLanes(lanes);
            } else if (newSpeed) {
                tools.setSelectedRoadSpeed(kmh);
            } else if (flipWalk) {
                tools.setSelectedRoadSidewalk(!walk);
            } else if (flipOneWay) {
                tools.setSelectedRoadOneWay(!oneWay);
            } else if (flipDir) {
                tools.reverseSelectedRoad();
            }
            edge = tools.roads().edge(road);
            if (edge == nullptr) {
                ImGui::End();
                return;
            }
        }
        // Leitungen entlang der Straße (Versorgung)
        ImGui::Spacing();
        Row lines;
        lines.gap = 6.0f;
        lines.next();
        const bool hasPower = (edge->utilities & RoadNetwork::kUtilityPower) != 0;
        const bool hasWater = (edge->utilities & RoadNetwork::kUtilityWater) != 0;
        const bool livePower = m_utilities && m_utilities->edgeSupplied(road, RoadNetwork::kUtilityPower);
        const bool liveWater = m_utilities && m_utilities->edgeSupplied(road, RoadNetwork::kUtilityWater);
        if (panelButton("##powerline", Icon::PowerLine, hasPower, "Stromleitung",
                        hasPower ? (livePower ? "An, mit Strom vom Kraftwerk. Klick = Leitung entfernen"
                                              : "An, aber an kein Kraftwerk angeschlossen. Klick = entfernen")
                                 : "Masten mit Kabeln entlang der Straße; Häuser bis 40 m bekommen Strom")) {
            tools.setSelectedRoadUtility(RoadNetwork::kUtilityPower, !hasPower);
        }
        lines.next();
        if (panelButton("##waterline", Icon::WaterPipe, hasWater, "Wasserleitung",
                        hasWater ? (liveWater ? "An, mit Wasser vom Wasserwerk. Klick = Leitung entfernen"
                                              : "An, aber an kein Wasserwerk angeschlossen. Klick = entfernen")
                                 : "Leitung unter der Straße (Kanaldeckel, Hydranten); Häuser bis 40 m bekommen Wasser")) {
            tools.setSelectedRoadUtility(RoadNetwork::kUtilityWater, !hasWater);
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
        const Icon icons[4] = {Icon::RuleRight, Icon::RulePriority, Icon::RuleLight, Icon::RuleStop};
        const char* names[4] = {"Rechts vor links", "Vorfahrtstraße", "Ampel", "Alle halten (Stop)"};
        const char* tips[4] = {"Wer von rechts kommt, fährt zuerst. Linksabbieger lassen den Gegenverkehr durch.",
                               "Eine Straße hat Vorfahrt, die anderen \"Vorfahrt achten\" oder \"Stop\". In der "
                               "Skizze einen Arm anklicken = Vorfahrt an/aus",
                               "Ampeln mit Phasen. Nummer anklicken = Phase bearbeiten",
                               "Stoppschild an jeder Zufahrt: wer zuerst gehalten hat, fährt zuerst"};
        Row row;
        row.gap = 6.0f;
        for (int i = 0; i < 4; ++i) {
            row.next();
            ImGui::PushID(i);
            if (panelButton("##rule", icons[i], rule == rules[i], names[i], tips[i]) && rule != rules[i]) {
                traffic->editJunction(node).rule = rules[i];
                traffic->applyJunction(node);
                tools.setJunctionPhase(-1);
            }
            ImGui::PopID();
        }
    }
    ImGui::Spacing();

    if (rule == JunctionRule::PriorityRoad) {
        // Skizze der Kreuzung, gedreht wie die Kamera: Arme anklicken = Vorfahrt an/aus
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
        Row prow;
        prow.gap = 6.0f;
        prow.next();
        if (panelButton("##autoprio", Icon::Auto, settings.priority.empty(), "Vorfahrt automatisch",
                        settings.priority.empty() ? "An: die breiteste Straße hat Vorfahrt. Arm anklicken = eigene Wahl"
                                                  : "Eigene Wahl zurücksetzen: die breiteste Straße hat Vorfahrt") &&
            !settings.priority.empty()) {
            traffic->editJunction(node).priority.clear();
            traffic->applyJunction(node);
        }
        prow.next();
        if (panelButton("##stopsigns", Icon::RuleStop, settings.stopSigns, "Nebenstraßen: Stop",
                        settings.stopSigns ? "An: Stoppschild statt \"Vorfahrt achten\""
                                           : "Aus: Nebenstraßen haben \"Vorfahrt achten\"")) {
            traffic->editJunction(node).stopSigns = !settings.stopSigns;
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
        Row row;
        row.gap = 6.0f;
        row.next();
        if (panelButton("##moves", Icon::Movements, phase < 0, "Fahrwege",
                        "Pfeil anklicken = sperren/freigeben. Vom Würfel am Spurende zu einer anderen Spur ziehen = "
                        "neuer Fahrweg",
                        true, 34.0f)) {
            tools.setJunctionPhase(-1);
        }
        for (int i = 0; i < count; ++i) {
            row.next();
            if (ImGui::GetCursorPosX() + 40.0f > right) {
                ImGui::NewLine();
            }
            char tip[64];
            std::snprintf(tip, sizeof(tip), "Phase %d: %.0f s grün%s\nPfeile anklicken = grün/rot", i + 1,
                          list[static_cast<size_t>(i)].duration, i == running ? " (läuft gerade)" : "");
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
        Row row;
        row.next();
        // nur Anzeige: Fahrwege-Modus ist aktiv, Erklärung im Hilfetext
        iconButton("##movesinfo", Icon::Movements, false, kPanelBtn, "Fahrwege bearbeiten",
                   "Pfeil anklicken = sperren/freigeben. Vom Würfel am Spurende zu einer anderen Spur ziehen = neuer "
                   "Fahrweg",
                   true);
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
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + kTopGap), ImGuiCond_Always,
                            ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, vp->WorkSize.y - kTopGap - kBottomGap));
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
    const std::string wanted = sanitizeSaveName(m_saveName);
    bool exists = false;
    for (const SaveInfo& s : g_saveList) {
        exists = exists || s.name == wanted;
    }
    const bool confirmSave = m_confirm == "save:" + wanted;
    const float btnW = kPanelBtn;
    ImGui::SetNextItemWidth(right - ImGui::GetCursorPosX() - btnW - 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, (btnW - ImGui::GetTextLineHeight()) * 0.5f));
    const bool enter = ImGui::InputText("##savename", m_saveName, sizeof(m_saveName), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopStyleVar();
    ImGui::SameLine(0.0f, 8.0f);
    const bool click = panelButton("##save", confirmSave ? Icon::Check : Icon::Save, confirmSave,
                                   confirmSave ? "Wirklich überschreiben?" : exists ? "Überschreiben" : "Speichern",
                                   confirmSave ? "Nochmal klicken = überschreiben"
                                   : exists    ? "Es gibt schon einen Spielstand mit diesem Namen"
                                               : "Unter diesem Namen speichern  ·  Strg+S");
    if (confirmSave) {
        problemText("Name gibt es schon - nochmal klicken zum Überschreiben.");
    }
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
    if (g_saveList.empty()) {
        hint("Noch keine gespeicherten Städte.");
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
        d->PushClipRect(p, ImVec2(p.x + w - 34.0f * 2.0f - 6.0f - 8.0f - 12.0f, p.y + rowH), true);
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
            ImGui::SetCursorScreenPos(ImVec2(p.x + w - 34.0f * 2.0f - 6.0f - 8.0f, by));
            if (panelButton("##yes", load ? Icon::Load : Icon::Trash, true, load ? "Ja, laden" : "Ja, löschen",
                            load ? "Die aktuelle Stadt wird ersetzt (nicht Gespeichertes geht verloren)"
                                 : "Kann nicht rückgängig gemacht werden",
                            true, 34.0f)) {
                m_saveRequest = {load ? SaveRequest::Kind::Load : SaveRequest::Kind::Delete, s.name};
                m_confirm.clear();
            }
            ImGui::SetCursorScreenPos(ImVec2(p.x + w - 34.0f - 8.0f, by));
            if (panelButton("##no", Icon::Close, false, "Abbrechen", nullptr, true, 34.0f)) {
                m_confirm.clear();
            }
        } else {
            ImGui::SetCursorScreenPos(ImVec2(p.x + w - 34.0f * 2.0f - 6.0f - 8.0f, by));
            if (s.valid && panelButton("##load", Icon::Load, false, "Laden", "Diese Stadt laden", true, 34.0f)) {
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
    {
        Row row;
        row.gap = 6.0f;
        row.next();
        const bool asking = m_confirm == "new";
        if (panelButton("##new", asking ? Icon::Check : Icon::NewCity, asking,
                        asking ? "Ja, neue Stadt" : "Neue Stadt",
                        asking ? "Nicht Gespeichertes geht verloren" : "Leere Landschaft ohne Straßen und Häuser")) {
            if (asking) {
                m_saveRequest = {SaveRequest::Kind::NewCity, {}, m_newSandbox};
                m_confirm.clear();
            } else {
                m_confirm = "new";
            }
        }
        if (asking) {
            row.next();
            if (panelButton("##newno", Icon::Close, false, "Abbrechen")) {
                m_confirm.clear();
            }
            row.next();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (kPanelBtn - ImGui::GetTextLineHeight()) * 0.5f);
            hint("Leere Landschaft beginnen?");
        }
    }
    // Sandkasten: unbegrenztes Geld (sonst Startbudget 50.000 €)
    {
        Row row;
        row.gap = 6.0f;
        row.next();
        if (panelButton("##sandbox", Icon::Coin, m_newSandbox, m_newSandbox ? "Sandkasten: an" : "Sandkasten: aus",
                        m_newSandbox ? "Neue Stadt mit unbegrenztem Geld: alles gratis"
                                     : "Neue Stadt mit 50.000 € Startbudget: Bauen kostet Geld\nAnklicken = Sandkasten mit unbegrenztem Geld")) {
            m_newSandbox = !m_newSandbox;
        }
        row.next();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (kPanelBtn - ImGui::GetTextLineHeight()) * 0.5f);
        hint(m_newSandbox ? "Neue Stadt: unbegrenztes Geld" : "Neue Stadt: 50.000 € Startbudget");
    }
    ImGui::End();
}

void Ui::setCityStats(CityStats* stats) {
    m_stats = stats;
    m_statsEdit = stats;
    g_budget = stats;
}

// Hauptgruppe der Leiste: 0 Transport, 1 Bauen, 2 Landschaft, 3 Planen, -1 keine
int Ui::groupOf(Tab t) {
    switch (t) {
    case Tab::Transport:
    case Tab::Transit: return 0;
    case Tab::Buildings:
    case Tab::Civic:
    case Tab::Parks:
    case Tab::Utility: return 1;
    case Tab::Nature:
    case Tab::Terrain:
    case Tab::Water: return 2;
    case Tab::Districts:
    case Tab::Maps: return 3;
    default: return -1;
    }
}

void Ui::openCategory(int index) {
    if (index < 0 || index > static_cast<int>(Tab::Transit)) {
        return;
    }
    m_tab = static_cast<Tab>(index);
    m_trayOpen = true;
    if (groupOf(m_tab) >= 0) {
        m_groupTab[groupOf(m_tab)] = m_tab;
    }
    m_lastTool = static_cast<int>(Tool::None); // beim Start ist kein Werkzeug aktiv: Reihe nicht gleich zuklappen
}

void Ui::buildMenu(BuildTools& tools, LotCollection& lots, bool& dreamStyle, TimeOfDay& time, bool& autoGrow,
                   int& weatherMode, int weatherNow) {
    buildSelectionPanel(tools, lots);
    buildTrafficPanel(tools);
    buildSavePanel();

    // Leiste: wenige Hauptgruppen, jede klappt eine Reihe mit ihren Kategorien auf
    struct Category {
        Tab tab;
        Icon icon;
        const char* name;
        const char* detail;
    };
    struct Group {
        Icon icon;
        const char* name;
        const char* detail;
    };
    static const Category kCategories[] = {
        {Tab::Transport, Icon::Road, "Straßen", "Gasse, Straße oder Hauptstraße ziehen  ·  Taste 1"},
        {Tab::Transit, Icon::Bus, "Nahverkehr", "Busse, Straßenbahn und Zug: Haltestellen, Bahnhöfe, Linien"},
        {Tab::Buildings, Icon::House, "Wohnhäuser", "Grundstücke zeichnen, Häuser wachsen lassen  ·  Taste 2"},
        {Tab::Civic, Icon::Civic, "Öffentliche Gebäude", "Feuerwehr, Krankenhaus, Schule, Kirche und mehr"},
        {Tab::Parks, Icon::Park, "Parks und Plätze", "Park, Stadtplatz, Brunnen, Denkmal: Fläche markieren wie ein Grundstück"},
        {Tab::Utility, Icon::Utility, "Versorgung", "Strom, Wasser und Müll: Werke bauen, Leitungen auf Straßen legen"},
        {Tab::Nature, Icon::Tree, "Natur", "Bäume, Büsche und Laternen setzen"},
        {Tab::Terrain, Icon::Mountain, "Gelände", "Gelände heben und senken"},
        {Tab::Water, Icon::Water, "Wasser", "Bäche und Flüsse zeichnen, Wasser auffüllen"},
        {Tab::Districts, Icon::District, "Stadtteile", "Bereiche umranden und benennen, Regeln wie Tempo 30 oder Rauchverbot"},
        {Tab::Maps, Icon::Map, "Karten", "Wo die Leute am glücklichsten sind, wo es sauber, sicher, ruhig ist ..."},
    };
    static const Group kGroups[] = {
        {Icon::GroupTransport, "Transport", "Straßen und Nahverkehr"},
        {Icon::GroupBuild, "Bauen", "Wohnhäuser, öffentliche Gebäude, Parks, Versorgung"},
        {Icon::GroupLand, "Landschaft", "Natur, Gelände und Wasser"},
        {Icon::GroupPlan, "Planen", "Stadtteile und Karten"},
    };
    constexpr int kGroupCount = 4;
    const auto groupOfTab = [](Tab t) { return groupOf(t); };

    // Zu welcher Kategorie gehört das aktive Werkzeug?
    const auto categoryOf = [&](Tool t, Tab& out) {
        switch (t) {
        case Tool::Road:
        case Tool::Circle: out = Tab::Transport; return true;
        case Tool::Lot:
            out = isPark(tools.civic())                                   ? Tab::Parks
                  : tools.civic() == CivicType::None                       ? Tab::Buildings
                  : isTransitDepot(tools.civic()) || isTrainStation(tools.civic())                  ? Tab::Transit
                  : utilityOf(tools.civic()) != UtilityService::None ? Tab::Utility
                                                                     : Tab::Civic;
            return true;
        case Tool::Utility: out = tools.utilityBit() == RoadNetwork::kUtilityTram ? Tab::Transit : Tab::Utility; return true;
        case Tool::Transit: out = Tab::Transit; return true;
        case Tool::Connect: out = Tab::Transport; return true;
        case Tool::District: out = Tab::Districts; return true;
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
            if (groupOfTab(t) >= 0) {
                m_groupTab[groupOfTab(t)] = t;
            }
        } else if (m_tab != Tab::View && m_tab != Tab::Maps) {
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
        if (m_tab != Tab::View && m_tab != Tab::Maps) {
            m_trayOpen = false;
        }
    }
    vSeparator(kCatSize);

    // Kategorie öffnen: Werkzeugreihe aufklappen und ihr erstes Werkzeug wählen (falls noch keins daraus aktiv)
    const auto activate = [&](Tab t) {
        const int g = groupOfTab(t);
        if (g >= 0) {
            m_groupTab[g] = t;
        }
        m_tab = t;
        m_trayOpen = true;
        if (hasCat && activeCat == t) {
            return;
        }
        switch (t) {
        case Tab::Transport: use(Tool::Road); break;
        case Tab::Buildings: use(Tool::Lot); break;
        case Tab::Civic:
            tools.setCivic(CivicType::FireStation);
            m_lastTool = static_cast<int>(tools.tool());
            break;
        case Tab::Parks:
            tools.setCivic(CivicType::Park);
            m_lastTool = static_cast<int>(tools.tool());
            break;
        case Tab::Districts: use(Tool::District); break;
        case Tab::Transit:
            tools.setTransitTool(BuildTools::TransitMode::Stop);
            m_lastTool = static_cast<int>(tools.tool());
            break;
        case Tab::Utility:
            tools.setUtilityTool(RoadNetwork::kUtilityPower, false);
            m_lastTool = static_cast<int>(tools.tool());
            break;
        case Tab::Nature: use(Tool::Nature); break;
        case Tab::Terrain: use(Tool::Terrain); break;
        case Tab::Water: use(Tool::River); break;
        default: break; // Karten: nur die Reihe
        }
    };

    // Hauptgruppen; ein Klick öffnet die zuletzt benutzte Kategorie der Gruppe
    for (int g = 0; g < kGroupCount; ++g) {
        if (g > 0) {
            ImGui::SameLine();
        }
        const bool open = m_trayOpen && groupOfTab(m_tab) == g;
        const bool on = hasCat && groupOfTab(activeCat) == g;
        ImGui::PushID(100 + g);
        if (iconButton("##grp", kGroups[g].icon, on, kCatSize, kGroups[g].name, kGroups[g].detail, !on && open)) {
            if (open) {
                m_trayOpen = false; // zweiter Klick klappt zu, das Werkzeug bleibt
            } else {
                activate(m_groupTab[g]);
            }
        }
        ImGui::PopID();
    }
    vSeparator(kCatSize);
    {
        const bool on = hasCat && activeCat == Tab::Demolish;
        if (iconButton("##demolish", Icon::Demolish, on, kCatSize, "Abreißen",
                       "Grundstück, Straßenstück oder Baum anklicken  ·  Taste 3")) {
            use(on ? Tool::None : Tool::Demolish);
            m_tab = Tab::Demolish;
            m_trayOpen = false;
        }
    }
    vSeparator(kCatSize);
    {
        const bool on = m_trayOpen && m_tab == Tab::View;
        if (iconButton("##view", Icon::View, on, kCatSize, "Ansicht", "Stil, Tageszeit, Schneefall, Steuerung")) {
            m_tab = Tab::View;
            m_trayOpen = !on;
        }
        ImGui::SameLine();
        if (iconButton("##walk", Icon::Walk, false, kCatSize, "Zu Fuß gehen",
                       "Ego-Modus: dort, wo die Kamera hinschaut, durch die Stadt laufen  ·  G\n"
                       "Maus schauen, WASD gehen, Shift rennen, Leertaste springen, L Taschenlampe, G/Esc zurück")) {
            m_walkRequest = true;
            m_trayOpen = false;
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
    // Reiter: Kategorien der Gruppe (nur wenn sie mehrere hat), darunter eine feine Linie
    if (groupOfTab(m_tab) >= 0) {
        const int g = groupOfTab(m_tab);
        int count = 0;
        for (const Category& c : kCategories) {
            count += groupOfTab(c.tab) == g ? 1 : 0;
        }
        if (count > 1) {
            bool firstTab = true;
            for (const Category& c : kCategories) {
                if (groupOfTab(c.tab) != g) {
                    continue;
                }
                if (!firstTab) {
                    ImGui::SameLine(0.0f, 4.0f);
                }
                firstTab = false;
                ImGui::PushID(200 + static_cast<int>(c.tab));
                const bool sel = m_tab == c.tab;
                const bool mapsSoft = c.tab == Tab::Maps && !sel && m_statMap != StatMap::None;
                if (iconButton("##tab", c.icon, sel, 32.0f, c.name, c.detail, mapsSoft) && !sel) {
                    activate(c.tab);
                }
                ImGui::PopID();
            }
            const ImVec2 wp = ImGui::GetWindowPos();
            const float ww = ImGui::GetWindowWidth();
            const float y = ImGui::GetCursorScreenPos().y + 1.0f;
            ImGui::GetWindowDrawList()->AddLine(ImVec2(wp.x + 10.0f, y), ImVec2(wp.x + ww - 10.0f, y),
                                                ImGui::GetColorU32(kHover), 1.0f);
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
        }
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
    // Warum es so nicht geht (Straße/Grundstück beim Zeichnen), rot am Ende der Reihe
    const auto showProblem = [&] {
        const std::string problem = tools.problemText();
        if (!problem.empty()) {
            const std::string text = "So nicht möglich: " + problem;
            centered(ImGui::GetTextLineHeight(), [&] {
                ImGui::PushStyleColor(ImGuiCol_Text, rgb(0.80f, 0.16f, 0.14f));
                ImGui::TextUnformatted(text.c_str());
                ImGui::PopStyleColor();
            });
        }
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
        // Vier Arten; alles Weitere (Gehweg, Tempo, Spuren, Einbahn) wird daneben eingestellt
        const RoadType types[] = {RoadType::Alley, RoadType::Street, RoadType::Avenue, RoadType::Footpath};
        const Icon icons[] = {Icon::Alley, Icon::Street, Icon::Avenue, Icon::Footpath};
        const char* names[] = {"Gasse", "Straße", "Hauptstraße", "Fußweg"};
        for (int i = 0; i < 4; ++i) {
            ImGui::PushID(i);
            const char* help = i == 3 ? "Nur für Fußgänger, z. B. neben Straßen ohne Gehweg\nQuer über eine Straße "
                                        "gezogen wird er zum Zebrastreifen (Autos warten)"
                                      : "Linksklick setzt Punkte\nEnter / Rechtsklick = fertig  ·  rastet an Straßen und "
                                        "Grundstücken ein";
            if (tool("##road", icons[i], roadTool && tools.roadType() == types[i], names[i], help)) {
                use(Tool::Road);
                tools.setRoadType(types[i]);
            }
            ImGui::PopID();
        }
        const bool circleTool = tools.tool() == Tool::Circle;
        if (isCarRoad(tools.roadType())) {
            next();
            vSeparator(kToolSize);
            firstTool = true;
            next();
            if (checkPill("##walk", "Gehweg", tools.roadSidewalk(), kToolSize, "Gehweg an beiden Seiten",
                          "Für neue Straßen. Später ändern: Straße anklicken")) {
                tools.setRoadSidewalk(!tools.roadSidewalk());
            }
            if (!circleTool) { // Kreisverkehr ist immer Einbahn
                next();
                if (checkPill("##oneway", "Einbahn", tools.roadOneWay(), kToolSize, "Einbahnstraße",
                              "Autos fahren nur in Zeichenrichtung (vom ersten zum letzten Punkt)\nSpäter: Straße anklicken = "
                              "umdrehen oder ausschalten")) {
                    tools.setRoadOneWay(!tools.roadOneWay());
                }
            }
            next();
            int lanes = tools.roadLanes();
            if (laneDrop(tools.roadType(), tools.roadOneWay(), lanes, kToolSize)) {
                tools.setRoadLanes(lanes);
            }
            next();
            int kmh = tools.roadSpeed();
            if (speedDrop(tools.roadType(), kmh, kToolSize)) {
                tools.setRoadSpeed(kmh);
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
        // Anschluss an eine Nachbarstadt (Handel, Pendler, Touristen)
        next();
        vSeparator(kToolSize);
        firstTool = true;
        if (tool("##connect", Icon::Signpost, tools.tool() == Tool::Connect, "Anschluss an Nachbarstadt",
                 "Straß" "enende (Sackgasse) oder Gleisende anklicken: dort geht es zu einer Nachbarstadt.\nWaren verkaufen und einkaufen, Pendler, Touristen. Anschluss nochmal anklicken = entfernen")) {
            use(Tool::Connect);
        }
        showProblem();
        break;
    }
    case Tab::Buildings: {
        if (tool("##lot", Icon::Lot, tools.tool() == Tool::Lot && tools.civic() == CivicType::None && tools.zone() == Zone::None, "Grundstück",
                 "Fläche zeichnen: Linksklick setzt Ecken, Enter = fertig\nHäuser entstehen aus der Form  ·  Haus "
                 "anklicken (Auswählen) = ausbauen")) {
            tools.setZone(Zone::None);
            m_lastTool = static_cast<int>(tools.tool());
        }
        // Zonen: Wohnen / Gewerbe / Industrie. Buchstabe und Nachfrage-Balken auf dem Knopf
        {
            struct ZoneButton {
                Zone zone;
                const char* letter;
                ImVec4 color;
                const char* detail;
            };
            const ZoneButton zones[] = {
                {Zone::Residential, "W", rgb(0.30f, 0.66f, 0.32f),
                 "Fläche zeichnen wie ein Grundstück: erst leer, Wohnhäuser entstehen von selbst\nje mehr Nachfrage (Balken), "
                 "desto schneller  ·  kostet nur die Fläche"},
                {Zone::Commercial, "G", rgb(0.27f, 0.50f, 0.86f),
                 "Läden und Büros entstehen von selbst\nNachfrage: Arbeitslose und zu wenig Läden  ·  Läden brauchen Waren aus "
                 "der Industrie"},
                {Zone::Industrial, "I", rgb(0.88f, 0.66f, 0.16f),
                 "Fabriken und Lager entstehen von selbst: viele Arbeitsplätze, Waren für die Läden (Lkw)\nMacht Lärm und "
                 "Schmutz: nicht direkt neben Wohnhäuser"},
            };
            const std::array<float, 3> demand = m_stats ? m_stats->zoneDemand() : std::array<float, 3>{};
            for (int i = 0; i < 3; ++i) {
                const ZoneButton& z = zones[i];
                ImGui::PushID(i);
                char name[64];
                std::snprintf(name, sizeof(name), "%s  (Nachfrage %+d %%)", zoneName(z.zone),
                              static_cast<int>(std::lround(demand[static_cast<size_t>(i)] * 100.0f)));
                if (tool("##zone", Icon::Lot, tools.zone() == z.zone, name, z.detail)) {
                    tools.setZone(z.zone);
                    m_lastTool = static_cast<int>(tools.tool());
                }
                const ImVec2 a = ImGui::GetItemRectMin();
                const ImVec2 b = ImGui::GetItemRectMax();
                ImDrawList* d = ImGui::GetWindowDrawList();
                ImFont* bold = g_fontBold ? g_fontBold : ImGui::GetFont();
                d->AddCircleFilled(ImVec2(b.x - 8.0f, a.y + 8.0f), 8.0f, ImGui::GetColorU32(z.color));
                const ImVec2 ts = bold->CalcTextSizeA(bold->FontSize * 0.8f, FLT_MAX, 0.0f, z.letter);
                d->AddText(bold, bold->FontSize * 0.8f, ImVec2(b.x - 8.0f - ts.x * 0.5f, a.y + 8.0f - ts.y * 0.5f),
                           IM_COL32(255, 255, 255, 255), z.letter);
                // Nachfrage-Balken unten (nach rechts = gefragt)
                const float v = std::clamp(demand[static_cast<size_t>(i)], -1.0f, 1.0f);
                const float mx = (a.x + b.x) * 0.5f;
                const float w = (b.x - a.x) * 0.5f - 5.0f;
                d->AddRectFilled(ImVec2(a.x + 5.0f, b.y - 4.0f), ImVec2(b.x - 5.0f, b.y - 2.0f), ImGui::GetColorU32(kHover));
                d->AddRectFilled(ImVec2(std::min(mx, mx + v * w), b.y - 5.0f), ImVec2(std::max(mx, mx + v * w), b.y - 1.0f),
                                 ImGui::GetColorU32(v >= 0.0f ? z.color : rgb(0.80f, 0.25f, 0.18f)), 2.0f);
                ImGui::PopID();
            }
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
        showProblem();
        break;
    }
    case Tab::Civic: {
        const Icon icons[] = {Icon::Fire,     Icon::Hospital, Icon::School,  Icon::Police,
                              Icon::TownHall, Icon::Church,   Icon::Library, Icon::Museum};
        for (int i = 1; i <= kCivicTypes; ++i) {
            const auto type = static_cast<CivicType>(i);
            if (utilityOf(type) != UtilityService::None || isPark(type) || isIndustry(type) || isCommerce(type) || isTransitDepot(type) || isTrainStation(type)) {
                continue; // Werke unter "Versorgung", Parks unter "Parks und Plätze", Industrie entsteht in Industriegebieten
            }
            ImGui::PushID(i);
            const Icon civicIcon = type == CivicType::NursingHome ? Icon::NursingHome
                                   : type == CivicType::Cemetery  ? Icon::Cemetery
                                                                  : icons[std::min(i - 1, 7)];
            if (tool("##civic", civicIcon, tools.civic() == type, civicInfo(type).name,
                     "Fläche markieren wie ein Grundstück\nGrößere Fläche = größeres Gebäude + Hof-Plätze  ·  "
                     "anklicken = Ausbaustufe 1-3")) {
                tools.setCivic(type);
                m_lastTool = static_cast<int>(tools.tool());
            }
            ImGui::PopID();
        }
        curveToggle();
        showProblem();
        break;
    }
    case Tab::Parks: {
        struct ParkButton {
            CivicType type;
            Icon icon;
            const char* detail;
        };
        const ParkButton parks[] = {
            {CivicType::Park, Icon::Park,
             "Wiese, Wege, Bäume, Bänke, Teich zum Schlittschuhlaufen\nNatur ++ und Freizeit + im Umkreis (90-130 m)\n"
             "Fläche markieren wie ein Grundstück  ·  anklicken = Ausbaustufe 1-3"},
            {CivicType::Square, Icon::Square,
             "Pflaster, Laternen, Bänke, Marktstände\nFreizeit ++ und Kultur + im Umkreis (140-190 m)\n"
             "Fläche markieren wie ein Grundstück  ·  anklicken = Ausbaustufe 1-3"},
            {CivicType::Fountain, Icon::Fountain,
             "Großer zugefrorener Zierbrunnen mit Bänken\nKultur + und Freizeit + im Umkreis (130-210 m)\n"
             "Kleine Fläche genügt  ·  anklicken = Ausbaustufe 1-3"},
            {CivicType::Monument, Icon::Monument,
             "Standbild auf Sockel, Beete, Laternen\nKultur ++ im Umkreis (170-270 m)\n"
             "Kleine Fläche genügt  ·  anklicken = Ausbaustufe 1-3"},
        };
        for (const ParkButton& pb : parks) {
            ImGui::PushID(static_cast<int>(pb.type));
            const std::string name = std::string(civicInfo(pb.type).name) + costSuffix(civicPrice(pb.type, 1, 0.0f));
            if (tool("##park", pb.icon, tools.civic() == pb.type, name.c_str(), pb.detail)) {
                tools.setCivic(pb.type);
                m_lastTool = static_cast<int>(tools.tool());
            }
            ImGui::PopID();
        }
        curveToggle();
        showProblem();
        break;
    }
    case Tab::Districts: {
        if (tool("##district", Icon::District, tools.tool() == Tool::District, "Stadtteil umranden",
                 "Ecken klicken, Startpunkt / Enter / Rechtsklick = fertig\nEcke ziehen = verschieben  ·  "
                 "Namen auf der Karte anklicken = Name und Regeln")) {
            use(Tool::District);
        }
        break;
    }
    case Tab::Transit:
        transitTray(tools, firstTool);
        break;
    case Tab::Utility: {
        // Werke (wie öffentliche Gebäude: Fläche markieren), dann Leitungen, dann Ansicht
        struct Plant {
            CivicType type;
            Icon icon;
            const char* detail;
        };
        const Plant plantTypes[] = {
            {CivicType::PowerCoal, Icon::PowerCoal, "Viel Strom (400 / 1000 / 2200 Haushalte je Stufe)\nFläche markieren wie ein Grundstück"},
            {CivicType::PowerWind, Icon::PowerWind, "Strom aus Wind: je Windrad 60 / 90 / 130 Haushalte\nGrößere Fläche = mehr Windräder"},
            {CivicType::PowerSolar, Icon::PowerSolar, "Strom aus der (Winter-)Sonne: wenig je Modul\nGrößere Fläche = mehr Module"},
            {CivicType::WaterWorks, Icon::WaterTower, "Wasser für 300 / 800 / 1800 Haushalte je Stufe\nFläche markieren wie ein Grundstück"},
            {CivicType::WasteDepot, Icon::Recycle, "Müllwagen holen den Müll im Umkreis ab (140 / 200 / 270 m)\nMehr Fläche = mehr Müllwagen"},
        };
        for (const Plant& pt : plantTypes) {
            ImGui::PushID(static_cast<int>(pt.type));
            if (tool("##plant", pt.icon, tools.civic() == pt.type, civicInfo(pt.type).name, pt.detail)) {
                tools.setCivic(pt.type);
                m_lastTool = static_cast<int>(tools.tool());
            }
            ImGui::PopID();
        }
        next();
        vSeparator(kToolSize);
        firstTool = true;
        const bool lineTool = tools.tool() == Tool::Utility;
        const bool power = lineTool && tools.utilityBit() == RoadNetwork::kUtilityPower;
        const bool water = lineTool && tools.utilityBit() == RoadNetwork::kUtilityWater;
        const bool erase = lineTool && tools.utilityErase();
        if (tool("##powerline", Icon::PowerLine, power && !erase, "Stromleitung verlegen",
                 "Über Straßen klicken oder ziehen: Masten mit Kabeln\nDie Leitung muss am Kraftwerk vorbeiführen;"
                 " Häuser bis 40 m daneben bekommen Strom")) {
            tools.setUtilityTool(RoadNetwork::kUtilityPower, false);
            m_lastTool = static_cast<int>(tools.tool());
        }
        if (tool("##waterline", Icon::WaterPipe, water && !erase, "Wasserleitung verlegen",
                 "Über Straßen klicken oder ziehen: Leitung unter der Straße (Kanaldeckel, Hydranten)\n"
                 "Muss am Wasserwerk vorbeiführen; Häuser bis 40 m daneben bekommen Wasser")) {
            tools.setUtilityTool(RoadNetwork::kUtilityWater, false);
            m_lastTool = static_cast<int>(tools.tool());
        }
        if (tool("##eraseline", Icon::Eraser, erase,
                 power || !lineTool ? "Stromleitung entfernen" : "Wasserleitung entfernen",
                 "Über Straßen klicken oder ziehen nimmt die Leitung weg\n(welche: zuletzt gewählte Leitung)")) {
            tools.setUtilityTool(lineTool ? tools.utilityBit() : RoadNetwork::kUtilityPower, !erase);
            m_lastTool = static_cast<int>(tools.tool());
        }
        next();
        vSeparator(kToolSize);
        firstTool = true;
        if (tool("##overlay", Icon::Overlay, m_utilityView, "Versorgungs-Ansicht",
                 "Leitungen farbig: gelb = Strom, blau = Wasser (blass = kein Werk angeschlossen)\n"
                 "Symbole über Häusern ohne Strom, Wasser oder Müllabfuhr")) {
            m_utilityView = !m_utilityView;
        }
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
        // Spieltempo (dasselbe wie oben an den Stadtwerten)
        if (tool("##pause", m_gameSpeed == 0 ? Icon::Play : Icon::Pause, m_gameSpeed == 0, m_gameSpeed == 0 ? "Weiter" : "Pause",
                 "Ganzes Spiel anhalten (Leertaste)")) {
            togglePause();
        }
        if (tool("##fast", Icon::Fast, m_gameSpeed == 3, "Schnell (3x)", "Alles dreimal so schnell  ·  nochmal = normal")) {
            setGameSpeed(m_gameSpeed == 3 ? 1 : 3);
        }
        next();
        vSeparator(kToolSize);
        firstTool = true;
        // Wetter: automatisch wechseln oder eine Wetterlage fest einstellen
        {
            static const char* kNames[4] = {"Klar", "Bewölkt, leichter Schnee", "Nebel", "Schneesturm"};
            const int now = std::clamp(weatherNow, 0, 3);
            char autoDetail[96];
            std::snprintf(autoDetail, sizeof(autoDetail), "Wetter wechselt von selbst  ·  jetzt: %s", kNames[now]);
            if (tool("##wauto", Icon::Auto, weatherMode < 0, "Wetter automatisch", autoDetail)) {
                weatherMode = -1;
            }
            static const Icon kIcons[4] = {Icon::Sun, Icon::WeatherCloud, Icon::WeatherFog, Icon::WeatherStorm};
            static const char* kDetails[4] = {
                "Sonne, keine Flocken  ·  Leute zufriedener, Solarstrom voll",
                "Grauer Himmel, sanfter Schneefall  ·  Autos etwas langsamer",
                "Dichter Nebel  ·  Autos langsam, mehr Unfälle, wenig Solar- und Windstrom",
                "Viel Schnee im Wind  ·  kaum Leute draußen, Autos langsam, viele Unfälle, Windstrom stark"};
            for (int i = 0; i < 4; ++i) {
                char id[16];
                std::snprintf(id, sizeof(id), "##w%d", i);
                if (tool(id, kIcons[i], weatherMode == i, kNames[i], kDetails[i])) {
                    weatherMode = weatherMode == i ? -1 : i; // nochmal = wieder automatisch
                }
            }
        }
        next();
        vSeparator(kToolSize);
        firstTool = true;
        tool("##help", Icon::Help, false, "Steuerung",
             "Rechte Maustaste: drehen  ·  Mittlere: schieben  ·  Mausrad: zoomen\nW A S D: schieben  ·  Q / E: "
             "drehen  ·  R / F: neigen  ·  T: Stil");
        break;
    }
    case Tab::Maps: {
        // Übersichtskarten: Boden und Häuser rot (schlecht) .. grün (gut); nochmal klicken = aus
        for (int i = 1; i < kStatMaps; ++i) {
            const auto m = static_cast<StatMap>(i);
            if (i == 2) {
                next();
                vSeparator(kToolSize);
                firstTool = true;
            }
            char id[16];
            std::snprintf(id, sizeof(id), "##map%d", i);
            if (tool(id, statMapIcon(m), m_statMap == m, statMapName(m), statMapHint(m))) {
                m_statMap = m_statMap == m ? StatMap::None : m;
            }
        }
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
    windowW /= m_uiScale; // vergrößerte Oberfläche: in logischen Punkten rechnen
    windowH /= m_uiScale;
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
    windowW /= m_uiScale; // vergrößerte Oberfläche: in logischen Punkten rechnen
    windowH /= m_uiScale;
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
            const std::string name = info.name + costSuffix(addonPrice(1));
            if (card(name.c_str(), info.levels[0], false, Icon::Plus) && pay(addonPrice(1))) {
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
            const double addonUp = addonPrice(addon->level + 1) - addonPrice(addon->level);
            const std::string upLabel = label + costSuffix(addonUp);
            if (card(upLabel.c_str(), info.levels[addon->level], true, Icon::Up) && pay(addonUp)) {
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
    windowW /= m_uiScale; // vergrößerte Oberfläche: in logischen Punkten rechnen
    windowH /= m_uiScale;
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

// ---------------------------------------------------------------------------
// Versorgung: Leitungen (Ansicht), Symbole über Häusern, Umkreis des Müllhofs
// ---------------------------------------------------------------------------
void Ui::drawUtilities(const BuildTools& tools, const RoadNetwork& roads, const Camera& camera, float windowW,
                       float windowH) {
    windowW /= m_uiScale; // vergrößerte Oberfläche: in logischen Punkten rechnen
    windowH /= m_uiScale;
    if (!m_utilities || windowW <= 0.0f || windowH <= 0.0f) {
        return;
    }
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
    const bool view = m_utilityView || tools.tool() == Tool::Utility;
    const glm::vec4 kPowerCol(0.98f, 0.78f, 0.12f, 1.0f);
    const glm::vec4 kWaterCol(0.22f, 0.56f, 0.98f, 1.0f);
    const glm::vec4 kWasteCol(0.88f, 0.48f, 0.12f, 1.0f);
    auto col = [](glm::vec4 c, float a) { return ImGui::GetColorU32(rgb(c.r, c.g, c.b, a)); };
    const glm::vec2 eye2(camera.eye.x, camera.eye.z);

    // Umkreis eines Müllhofs: ausgewählt immer, in der Ansicht alle (blasser)
    auto ring = [&](glm::vec2 c, float baseY, float radius, float fillA, float lineA) {
        constexpr int kSeg = 96;
        std::vector<ImVec2> pts;
        bool all = true;
        for (int k = 0; k < kSeg; ++k) {
            const float a = glm::two_pi<float>() * static_cast<float>(k) / static_cast<float>(kSeg);
            ImVec2 s;
            if (project(glm::vec3(c.x + std::cos(a) * radius, baseY + 0.3f, c.y + std::sin(a) * radius), s, false)) {
                pts.push_back(s);
            } else {
                all = false;
                pts.push_back(ImVec2(-1e5f, -1e5f));
            }
        }
        if (all && fillA > 0.0f) {
            draw->AddConvexPolyFilled(pts.data(), kSeg, col(kWasteCol, fillA));
        }
        for (int k = 0; k < kSeg; ++k) {
            const ImVec2 a = pts[static_cast<size_t>(k)];
            const ImVec2 b = pts[static_cast<size_t>((k + 1) % kSeg)];
            if (a.x > -1e4f && b.x > -1e4f && (k / 3) % 2 == 0) {
                draw->AddLine(a, b, col(kWasteCol, lineA), 3.0f);
            }
        }
    };
    const uint32_t selLot = tools.selected() ? tools.selected()->lot : 0;
    for (const PlantInfo& p : m_utilities->plants()) {
        if (p.service != UtilityService::Waste) {
            continue;
        }
        if (p.lot == selLot) {
            ring(p.position, p.baseY, p.radius, 0.16f, 0.9f);
        } else if (view) {
            ring(p.position, p.baseY, p.radius, 0.0f, 0.45f);
        }
    }

    // Versorgungs-Ansicht: Leitungen entlang der Straßen (gelb Strom, blau Wasser; blass = ohne Werk)
    if (view) {
        for (const auto& [id, e] : roads.edges()) {
            if (e.utilities == 0 || e.path.size() < 2) {
                continue;
            }
            if (glm::distance(e.path.front(), eye2) > 600.0f && glm::distance(e.path.back(), eye2) > 600.0f) {
                continue;
            }
            for (int k = 0; k < 2; ++k) {
                const uint8_t bit = k == 0 ? RoadNetwork::kUtilityPower : RoadNetwork::kUtilityWater;
                if (!(e.utilities & bit)) {
                    continue;
                }
                const bool live = m_utilities->edgeSupplied(id, bit);
                const ImU32 c = col(k == 0 ? kPowerCol : kWaterCol, live ? 0.95f : 0.35f);
                const float side = (k == 0 ? 1.0f : -1.0f) * std::min(1.2f, e.width * 0.25f);
                // Punkte etwa alle 3 m, seitlich versetzt
                ImVec2 prev;
                bool havePrev = false;
                float arc = 0.0f;
                for (size_t i = 0; i + 1 < e.path.size(); ++i) {
                    const glm::vec2 a = e.path[i];
                    const glm::vec2 b = e.path[i + 1];
                    const float len = glm::length(b - a);
                    if (len < 1e-4f) {
                        continue;
                    }
                    const glm::vec2 dir = (b - a) / len;
                    const glm::vec2 n(-dir.y, dir.x);
                    const int steps = std::max(1, static_cast<int>(len / 3.0f));
                    for (int s = (i == 0 ? 0 : 1); s <= steps; ++s) {
                        const float t = static_cast<float>(s) / static_cast<float>(steps);
                        const glm::vec2 q = a + (b - a) * t + n * side;
                        const float y = roads.heightOnEdge(id, arc + len * t) + 0.35f;
                        ImVec2 sp;
                        if (project(glm::vec3(q.x, y, q.y), sp, false)) {
                            if (havePrev) {
                                draw->AddLine(prev, sp, c, live ? 5.0f : 3.5f);
                            }
                            prev = sp;
                            havePrev = true;
                        } else {
                            havePrev = false;
                        }
                    }
                    arc += len;
                }
            }
        }
    }

    // Symbole über Häusern: was fehlt (Strom, Wasser, Müllabfuhr / Müllberg)
    const ImU32 paper = ImGui::GetColorU32(rgb(0.98f, 0.97f, 0.95f));
    const ImU32 shadow = IM_COL32(0, 0, 0, 60);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float maxDist = view ? 420.0f : 160.0f; // ohne Versorgungs-Ansicht nur in der Nähe
    for (const HouseSupply& h : m_utilities->houses()) {
        if (h.plant) {
            continue;
        }
        const bool noPower = !h.power;
        const bool noWater = !h.water;
        const bool trash = h.garbage >= 1.0f || (view && !h.wasteService);
        if (!noPower && !noWater && !trash) {
            continue;
        }
        const glm::vec3 top(h.center.x, h.topY + 2.2f, h.center.y);
        const float d = glm::distance(top, camera.eye);
        if (d > maxDist) {
            continue;
        }
        ImVec2 c;
        if (!project(top, c, true)) {
            continue;
        }
        const float s = std::clamp(70.0f / d, 0.55f, 1.1f);
        const float r = 11.0f * s;
        struct Badge {
            Icon icon;
            glm::vec4 color;
            const char* title;
            const char* detail;
        };
        Badge badges[3];
        int n = 0;
        if (noPower) {
            badges[n++] = {Icon::Bolt, kPowerCol, "Kein Strom",
                           h.powerReach ? "Kraftwerke am Netz ausgelastet" : "Keine Stromleitung bis 40 m"};
        }
        if (noWater) {
            badges[n++] = {Icon::Drop, kWaterCol, "Kein Wasser",
                           h.waterReach ? "Wasserwerke am Netz ausgelastet" : "Keine Wasserleitung bis 40 m"};
        }
        if (trash) {
            badges[n++] = {Icon::Trash, kWasteCol, h.garbage >= 1.0f ? "Müllberg" : "Keine Müllabfuhr",
                           h.wasteService ? "Der Müllwagen kommt bald" : "Kein Müllhof in Reichweite"};
        }
        // Ohne Versorgungs-Ansicht nur ein Symbol je Haus (das wichtigste), Tooltip nennt alles was fehlt
        std::string allDetail;
        if (!view && n > 1) {
            for (int i = 0; i < n; ++i) {
                allDetail += std::string(i ? "\n" : "") + badges[i].title + ": " + badges[i].detail;
            }
            badges[0].title = "Versorgung fehlt";
            badges[0].detail = allDetail.c_str();
            n = 1;
        }
        const float gap = r * 2.3f;
        float x = c.x - gap * static_cast<float>(n - 1) * 0.5f;
        for (int i = 0; i < n; ++i, x += gap) {
            const ImVec2 bc(x, c.y);
            draw->AddCircleFilled(ImVec2(bc.x + 1.0f, bc.y + 1.5f), r, shadow, 24);
            draw->AddCircleFilled(bc, r, paper, 24);
            draw->AddCircle(bc, r, col(badges[i].color, 1.0f), 24, 2.0f);
            drawIcon(draw, badges[i].icon, bc, r * 1.15f, col(badges[i].color, 1.0f));
            // durchgestrichen: fehlt
            draw->AddLine(ImVec2(bc.x - r * 0.62f, bc.y + r * 0.62f), ImVec2(bc.x + r * 0.62f, bc.y - r * 0.62f),
                          ImGui::GetColorU32(rgb(0.80f, 0.16f, 0.12f)), 2.2f * s);
            const float dx = mouse.x - bc.x;
            const float dy = mouse.y - bc.y;
            if (dx * dx + dy * dy < r * r && !ImGui::GetIO().WantCaptureMouse) {
                tooltip(badges[i].title, badges[i].detail);
            }
        }
    }
}


// ---------------------------------------------------------------------------
// Stadtwerte: Anzeige oben, Legende der Karte, Gesichter über Häusern
// ---------------------------------------------------------------------------
void Ui::drawWalkHud(bool lampOn, bool running, const CarHud& car, float windowW, float windowH) {
    windowW /= m_uiScale; // vergrößerte Oberfläche: in logischen Punkten rechnen
    windowH /= m_uiScale;
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    // Fadenkreuz: kleiner Punkt mit Ring
    const ImVec2 c(windowW * 0.5f, windowH * 0.5f);
    if (!car.inside) {
        draw->AddCircleFilled(c, 2.5f, IM_COL32(255, 255, 255, 220));
        draw->AddCircle(c, 6.0f, IM_COL32(0, 0, 0, 90), 0, 1.5f);
    }
    // Kleine Karte mit Text (Meldung, Einsteigen, Tacho)
    auto pill = [&](ImVec2 mid, Icon icon, const char* text, float alpha, bool strong) {
        const ImVec2 ts = ImGui::CalcTextSize(text);
        const float w = ts.x + 22.0f + 8.0f + 32.0f;
        const ImVec2 a(mid.x - w * 0.5f, mid.y - 19.0f), b(mid.x + w * 0.5f, mid.y + 19.0f);
        const int al = static_cast<int>(alpha * 235.0f);
        draw->AddRectFilled(ImVec2(a.x, a.y + 3.0f), ImVec2(b.x, b.y + 3.0f), IM_COL32(0, 0, 0, static_cast<int>(alpha * 30.0f)), 19.0f);
        draw->AddRectFilled(a, b, strong ? IM_COL32(240, 120, 90, al) : IM_COL32(255, 255, 255, al), 19.0f);
        const ImU32 col = strong ? IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.0f)) : IM_COL32(60, 60, 70, static_cast<int>(alpha * 255.0f));
        drawIcon(draw, icon, ImVec2(a.x + 16.0f + 11.0f, mid.y), 22.0f, col);
        draw->AddText(ImVec2(a.x + 16.0f + 30.0f, mid.y - ts.y * 0.5f), col, text);
    };
    if (car.canEnter) {
        pill(ImVec2(c.x, windowH - 92.0f), Icon::CarDoor, "E", 1.0f, true);
    }
    if (car.driving) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%.0f km/h", car.kmh);
        pill(ImVec2(c.x, windowH - 92.0f), Icon::Fast, buf, 1.0f, false);
    }
    if (car.note && car.noteAlpha > 0.01f) {
        pill(ImVec2(c.x, 60.0f), Icon::Car, car.note, std::min(1.0f, car.noteAlpha), false);
    }
    // Tastenhinweise unten: Symbol + Taste
    struct Hint {
        Icon icon;
        const char* key;
        bool on;
    };
    std::vector<Hint> hints;
    if (car.inside) {
        hints = {{Icon::SteeringWheel, "W A S D", false}, {Icon::Pause, "Leertaste", false}, {Icon::Mouse, "Maus", false},
                 {Icon::CarDoor, "E", false}, {Icon::Close, "G / Esc", false}};
    } else {
        hints = {{Icon::Walk, "W A S D", false}, {Icon::Fast, "Shift", running}, {Icon::Up, "Leertaste", false},
                 {Icon::Lamp, "L", lampOn}, {Icon::Car, "C", false}, {Icon::Close, "G / Esc", false}};
    }
    const float iconSize = 22.0f;
    const float gap = 18.0f;
    float width = 0.0f;
    for (const Hint& h : hints) {
        width += iconSize + 6.0f + ImGui::CalcTextSize(h.key).x + gap;
    }
    width -= gap;
    const float padX = 16.0f;
    const float height = 40.0f;
    const ImVec2 lo(c.x - width * 0.5f - padX, windowH - height - 18.0f);
    const ImVec2 hi(c.x + width * 0.5f + padX, windowH - 18.0f);
    draw->AddRectFilled(ImVec2(lo.x, lo.y + 3.0f), ImVec2(hi.x, hi.y + 3.0f), IM_COL32(0, 0, 0, 30), height * 0.5f);
    draw->AddRectFilled(lo, hi, IM_COL32(255, 255, 255, 225), height * 0.5f);
    float x = lo.x + padX;
    const float midY = (lo.y + hi.y) * 0.5f;
    for (const Hint& h : hints) {
        const ImU32 col = h.on ? IM_COL32(240, 120, 90, 255) : IM_COL32(60, 60, 70, 255);
        drawIcon(draw, h.icon, ImVec2(x + iconSize * 0.5f, midY), iconSize, col);
        x += iconSize + 6.0f;
        const ImVec2 ts = ImGui::CalcTextSize(h.key);
        draw->AddText(ImVec2(x, midY - ts.y * 0.5f), IM_COL32(60, 60, 70, 255), h.key);
        x += ts.x + gap;
    }
}

// Symbol einer Bürger-Meldung
static Icon noteIcon(NoteTopic t) {
    switch (t) {
        case NoteTopic::Noise: return Icon::Noise;
        case NoteTopic::Dirt:
        case NoteTopic::Garbage: return Icon::Clean;
        case NoteTopic::Power: return Icon::Bolt;
        case NoteTopic::Water: return Icon::Drop;
        case NoteTopic::Jobs: return Icon::Work;
        case NoteTopic::School:
        case NoteTopic::Seats: return Icon::School;
        case NoteTopic::Taxes:
        case NoteTopic::Money: return Icon::Coin;
        case NoteTopic::Safety:
        case NoteTopic::Crime: return Icon::Police;
        case NoteTopic::Health:
        case NoteTopic::Care: return Icon::Hospital;
        case NoteTopic::Transit: return Icon::BusStop;
        case NoteTopic::Nature: return Icon::TreeRound;
        case NoteTopic::Fire: return Icon::Fire;
        case NoteTopic::Baby:
        case NoteTopic::MoveIn:
        case NoteTopic::Record: return Icon::People;
        case NoteTopic::Level:
        case NoteTopic::NewBuilding: return Icon::Upgrade;
        case NoteTopic::Graves: return Icon::Church;
        case NoteTopic::Goods: return Icon::Van;
    }
    return Icon::Speech;
}

void Ui::drawCityStats(const Camera& camera, float windowW, float windowH) {
    windowW /= m_uiScale; // vergrößerte Oberfläche: in logischen Punkten rechnen
    windowH /= m_uiScale;
    if (!m_stats || windowW <= 0.0f || windowH <= 0.0f) {
        return;
    }
    const CityStats& s = *m_stats;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float centerX = vp->WorkPos.x + vp->WorkSize.x * 0.5f;
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoFocusOnAppearing;

    // ---- Leiste oben: Einwohner | Geld | Zufriedenheit ----
    ImGui::SetNextWindowPos(ImVec2(centerX, vp->WorkPos.y + 12.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 2.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f);
    ImGui::Begin("Stadtwerte", nullptr, flags);
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        softShadow(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), 16.0f);
    }
    bool firstBlock = true;
    // Block: Symbol + Wert (Erklärung im Tooltip)
    const auto block = [&](const char* id, Icon icon, ImU32 iconCol, const std::string& value, const char* tipTitle,
                           const std::string& tipDetail) {
        if (!firstBlock) {
            ImGui::SameLine(0.0f, 10.0f);
            vSeparator(28.0f);
        }
        firstBlock = false;
        ImFont* bold = g_fontBold ? g_fontBold : ImGui::GetFont();
        const ImVec2 vs = bold->CalcTextSizeA(bold->FontSize, FLT_MAX, 0.0f, value.c_str());
        const float w = 32.0f + vs.x + 2.0f;
        const float h = 28.0f;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
        ImDrawList* d = ImGui::GetWindowDrawList();
        if (ImGui::IsItemHovered()) {
            d->AddRectFilled(ImVec2(p.x - 4.0f, p.y - 1.0f), ImVec2(p.x + w + 4.0f, p.y + h + 1.0f), ImGui::GetColorU32(kHover), 9.0f);
        }
        drawIcon(d, icon, ImVec2(p.x + 12.0f, p.y + h * 0.5f), 22.0f, iconCol);
        d->AddText(bold, bold->FontSize, ImVec2(p.x + 32.0f, p.y + (h - vs.y) * 0.5f), ImGui::GetColorU32(kInk), value.c_str());
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            tooltip(tipTitle, tipDetail.empty() ? nullptr : tipDetail.c_str());
        }
        return clicked;
    };
    ImVec2 moneyAt(0.0f, 0.0f); // unter der Stadtkasse: Buchungen
    char buf[160];
    {
        const int pct = s.capacity() > 0 ? static_cast<int>(std::lround(100.0 * s.population() / s.capacity())) : 0;
        std::string tip = "Platz für " + groupDigits(s.capacity()) + " (" + std::to_string(pct) + " % belegt, " +
                          groupDigits(s.freePlaces()) + " frei)";
        const int appeal = static_cast<int>(std::lround(s.appeal() * 100.0f));
        tip += "\nBeliebtheit der Stadt: " + std::to_string(appeal) + " %" +
               (appeal >= 60 ? " \xe2\x80\x93 viele wollen herziehen" : appeal >= 25 ? "" : " \xe2\x80\x93 kaum jemand zieht her");
        tip += "\nLetzte 5 Minuten: +" + groupDigits(s.movedIn()) + " eingezogen, \xe2\x88\x92" + groupDigits(s.movedOut()) +
               " weggezogen";
        tip += "\n\nArbeitsplätze: " + groupDigits(s.jobs()) + " für " + groupDigits(s.workers()) + " Arbeitende";
        if (s.unemployed() > 0) {
            tip += "\n" + groupDigits(s.unemployed()) + " arbeitslos: Läden, Geschäftshäuser und öffentliche Gebäude bringen Arbeit";
        }
        {
            const CityStats::AgeInfo& ai = s.ages();
            tip += "\n\nKinder " + groupDigits(ai.kids) + "  \xc2\xb7  Erwachsene " + groupDigits(ai.adults) + "  \xc2\xb7  Senioren " +
                   groupDigits(ai.seniors);
            tip += "\nSchulplätze: " + groupDigits(ai.schoolSeats) + (ai.kids > ai.schoolSeats ? "  (zu wenig!)" : "");
            tip += "\nPflegeplätze: " + groupDigits(ai.careSeats) + " (je 3 Senioren)" +
                   (ai.seniors > ai.careSeats * 3 ? "  (zu wenig!)" : "");
            tip += "\nFriedhof: " + groupDigits(ai.gravesUsed) + " von " + groupDigits(ai.graves) + " Gräbern belegt" +
                   (ai.deaths > 0 && ai.gravesUsed >= ai.graves ? "  (voll!)" : "");
            tip += "\nGeburten " + groupDigits(ai.births) + ", Sterbefälle " + groupDigits(ai.deaths);
        }
        tip += "\n\nFamilien ziehen von außerhalb in die besten freien Wohnungen.\nUnzufriedene und Arbeitslose ziehen weg.";
        block("##pop", Icon::People, ImGui::GetColorU32(kInk), groupDigits(s.population()), "Einwohner", tip);
    }
    {
        std::string tip = "Steuern: jeder Einwohner und jeder Laden (" + std::to_string(s.shops()) +
                          ") zahlt laufend,\nzufriedene Leute zahlen mehr (gerade " + euro(s.incomePerMinute()) + " pro Minute).";
        if (s.sandbox()) {
            tip += "\n\nSandkasten: unbegrenztes Geld, Bauen ist gratis.";
        } else {
            tip += "\n\nBauen kostet Geld: Straßen, Grundstücke, Häuser, Ausbau,\nöffentliche Gebäude, Leitungen, Anbauten, Bäume ...\n"
                   "Abreißen: die Hälfte kommt zurück, der Bagger kostet " + euro(kDemolishFee) + ".";
            if (s.startHelp() > 0.01f) {
                tip += "\n\nStarthilfe: Bauen ist gerade " + std::to_string(static_cast<int>(std::lround((1.0 - s.priceFactor()) * 100.0))) +
                       " % günstiger, und das Land zahlt\neinen Teil des Unterhalts. Sie läuft bis " +
                       std::to_string(static_cast<int>(CityStats::kHelpEnd)) + " Einwohner langsam aus.";
            }
            tip += "\n\nFürs Bauen ausgegeben: " + euro(s.spent());
        }
        tip += "\nInsgesamt an Steuern eingenommen: " + euro(s.earned());
        const bool broke = !s.sandbox() && s.money() < 0.5;
        if (block("##money", Icon::Coin, ImGui::GetColorU32(broke ? rgb(0.82f, 0.25f, 0.18f) : rgb(0.80f, 0.60f, 0.12f)),
              s.sandbox() ? std::string("\xe2\x88\x9e") : euro(s.money()), "Stadtkasse", tip + "\n\nKlick: Haushalt (Steuern, Unterhalt, Kredite)")) {
            m_budgetOpen = !m_budgetOpen;
        }
        moneyAt = ImVec2((ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f, ImGui::GetItemRectMax().y);
    }
    if (s.population() > 0) { // Zufriedenheit erst, wenn jemand in der Stadt wohnt
        const float h = s.happiness();
        std::string detail;
        for (int i = 0; i < kFactors; ++i) {
            const auto f = static_cast<Factor>(i);
            std::snprintf(buf, sizeof(buf), "%s%s: %d %%", i ? "\n" : "", factorName(f),
                          static_cast<int>(std::lround(s.average(f) * 100.0f)));
            detail += buf;
        }
        detail += "\n\nKarten (Knopf unten) zeigen, wo was fehlt";
        if (s.population() > 0) {
            std::snprintf(buf, sizeof(buf), "%d %%", static_cast<int>(std::lround(h * 100.0f)));
        } else {
            std::snprintf(buf, sizeof(buf), "–");
        }
        block("##happy", h >= 0.5f ? Icon::Smile : Icon::Frown, ImGui::GetColorU32(valueColor(h)), buf,
              s.population() > 0 ? moodWord(h) : "Zufriedenheit", detail);
    }
    // Spieltempo: Pause / 1x / 2x / 3x
    {
        ImGui::SameLine(0.0f, 10.0f);
        vSeparator(28.0f);
        ImGui::SameLine(0.0f, 8.0f);
        ImFont* bold = g_fontBold ? g_fontBold : ImGui::GetFont();
        const char* labels[] = {"", "1\xc3\x97", "2\xc3\x97", "3\xc3\x97"};
        const char* tips[] = {"Pause (Leertaste)", "Normal", "Doppelt so schnell", "Dreimal so schnell"};
        for (int i = 0; i < 4; ++i) {
            if (i > 0) {
                ImGui::SameLine(0.0f, 2.0f);
            }
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const ImVec2 sz(30.0f, 28.0f);
            ImGui::PushID(i);
            const bool clicked = ImGui::InvisibleButton("##speed", sz);
            ImGui::PopID();
            const bool on = m_gameSpeed == i;
            const bool hov = ImGui::IsItemHovered();
            ImDrawList* d = ImGui::GetWindowDrawList();
            if (on || hov) {
                d->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::GetColorU32(on ? kAccent : kHover), 9.0f);
            }
            const ImU32 ink = ImGui::GetColorU32(on ? rgb(1.0f, 1.0f, 1.0f) : kInk);
            if (i == 0) {
                drawIcon(d, Icon::Pause, ImVec2(p.x + sz.x * 0.5f, p.y + sz.y * 0.5f), 18.0f, ink);
            } else {
                const ImVec2 ts = bold->CalcTextSizeA(bold->FontSize, FLT_MAX, 0.0f, labels[i]);
                d->AddText(bold, bold->FontSize, ImVec2(p.x + (sz.x - ts.x) * 0.5f, p.y + (sz.y - ts.y) * 0.5f), ink, labels[i]);
            }
            if (clicked) {
                i == 0 ? togglePause() : setGameSpeed(i);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                tooltip("Spieltempo", tips[i]);
            }
        }
        // Statistik (Verläufe): erst, wenn es etwas zu zeigen gibt (Einwohner und ein paar Messpunkte)
        if (s.population() > 0 && s.history().size() >= 3) {
            ImGui::SameLine(0.0f, 8.0f);
            vSeparator(28.0f);
            ImGui::SameLine(0.0f, 8.0f);
            if (iconButton("##history", Icon::Chart, m_historyOpen, 28.0f, "Statistik",
                           "Verläufe: Einwohner, Geld, Zufriedenheit, Arbeit, Einnahmen und Ausgaben")) {
                m_historyOpen = !m_historyOpen;
            }
        }
        // Handel: sobald es einen Anschluss an eine Nachbarstadt gibt
        if (m_trade != nullptr && m_trade->connected()) {
            ImGui::SameLine(0.0f, 4.0f);
            if (iconButton("##trade", Icon::Trade, m_tradeOpen, 28.0f, "Handel",
                           "Nachbarst\xc3\xa4" "dte: Waren, Pendler und Touristen")) {
                m_tradeOpen = !m_tradeOpen;
            }
        }
        // Bürger-Meldungen (Verlauf): sobald jemand etwas gesagt hat
        if (!s.noteLog().empty()) {
            ImGui::SameLine(0.0f, 4.0f);
            if (iconButton("##notes", Icon::Speech, m_notesOpen, 28.0f, "Meldungen",
                           "Was die Leute sagen: Beschwerden, Ereignisse und Warnungen.\nKlick auf eine Meldung zeigt das Haus.")) {
                m_notesOpen = !m_notesOpen;
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(3);

    // Seitenfenster: links Haushalt oder Handel, rechts Statistik oder Meldungen - das zuletzt geoeffnete gewinnt
    {
        static bool prevBudget = false, prevTrade = false, prevHistory = false, prevNotes = false;
        if (m_budgetOpen && !prevBudget) { m_tradeOpen = false; }
        if (m_tradeOpen && !prevTrade) { m_budgetOpen = false; }
        if (m_historyOpen && !prevHistory) { m_notesOpen = false; }
        if (m_notesOpen && !prevNotes) { m_historyOpen = false; }
        prevBudget = m_budgetOpen; prevTrade = m_tradeOpen; prevHistory = m_historyOpen; prevNotes = m_notesOpen;
    }
    drawBudgetWindow();
    drawHistoryWindow();
    drawNotesWindow();
    drawTradeWindow();

    // ---- Buchungen unter der Stadtkasse ("−1.240 €" rot, "+300 €" grün), "Nicht genug Geld" ----
    {
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        ImFont* bold = g_fontBold ? g_fontBold : ImGui::GetFont();
        const auto pill = [&](ImVec2 c, const std::string& text, ImVec4 col, float alpha) {
            const ImVec2 ts = bold->CalcTextSizeA(bold->FontSize, FLT_MAX, 0.0f, text.c_str());
            const ImVec2 p0(c.x - ts.x * 0.5f - 9.0f, c.y);
            const ImVec2 p1(c.x + ts.x * 0.5f + 9.0f, c.y + ts.y + 8.0f);
            fg->AddRectFilled(ImVec2(p0.x + 1.0f, p0.y + 1.5f), ImVec2(p1.x + 1.0f, p1.y + 1.5f), IM_COL32(0, 0, 0, static_cast<int>(45 * alpha)), 10.0f);
            fg->AddRectFilled(p0, p1, ImGui::GetColorU32(rgb(0.98f, 0.97f, 0.95f, alpha)), 10.0f);
            col.w = alpha;
            fg->AddText(bold, bold->FontSize, ImVec2(p0.x + 9.0f, p0.y + 4.0f), ImGui::GetColorU32(col), text.c_str());
            return p1.y;
        };
        float y = moneyAt.y + 6.0f;
        for (const CityStats::Charge& c : s.charges()) {
            const float t = std::clamp(c.age / 3.5f, 0.0f, 1.0f);
            const float alpha = 1.0f - std::max(0.0f, (t - 0.55f) / 0.45f);
            const std::string text = (c.amount > 0.0 ? "\xe2\x88\x92" : "+") + euro(std::abs(c.amount));
            y = pill(ImVec2(moneyAt.x, y + 4.0f * t), text, c.amount > 0.0 ? rgb(0.82f, 0.25f, 0.18f) : rgb(0.18f, 0.62f, 0.30f), alpha) + 4.0f;
        }
        const double since = ImGui::GetTime() - g_moneyFlashTime;
        if (since < 3.0) {
            const float alpha = since < 2.2 ? 1.0f : static_cast<float>(1.0 - (since - 2.2) / 0.8);
            pill(ImVec2(moneyAt.x, y), g_moneyFlash, rgb(0.82f, 0.25f, 0.18f), alpha);
        }
        // Kosten der Planung am Mauszeiger
        if (m_planCost > 0.5 && !s.sandbox() && !ImGui::GetIO().WantCaptureMouse) {
            const ImVec2 m = ImGui::GetIO().MousePos;
            const std::string text = std::string(m_planTooExpensive ? "Zu teuer: " : "") + "ca. " + euro(m_planCost);
            pill(ImVec2(m.x + 18.0f + bold->CalcTextSizeA(bold->FontSize, FLT_MAX, 0.0f, text.c_str()).x * 0.5f, m.y + 14.0f), text,
                 m_planTooExpensive ? rgb(0.82f, 0.25f, 0.18f) : kInk, 1.0f);
        }
    }

    // ---- Legende der Übersichtskarte ----
    if (m_statMap != StatMap::None) {
        ImGui::SetNextWindowPos(ImVec2(centerX, vp->WorkPos.y + 66.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 6.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 4.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14.0f);
        ImGui::Begin("Kartenlegende", nullptr, flags);
        {
            const ImVec2 wp = ImGui::GetWindowPos();
            const ImVec2 ws = ImGui::GetWindowSize();
            softShadow(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), 14.0f);
        }
        const float rowH = 30.0f;
        const float y0 = ImGui::GetCursorPosY();
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(24.0f, rowH));
            drawIcon(ImGui::GetWindowDrawList(), statMapIcon(m_statMap), ImVec2(p.x + 12.0f, p.y + rowH * 0.5f), 20.0f,
                     ImGui::GetColorU32(kInk));
        }
        ImGui::SameLine();
        ImGui::SetCursorPosY(y0 + (rowH - ImGui::GetTextLineHeight()) * 0.5f - 1.0f);
        title(statMapName(m_statMap));
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            tooltip(statMapName(m_statMap), statMapHint(m_statMap));
        }
        // Farbverlauf schlecht .. gut
        ImGui::SameLine(0.0f, 14.0f);
        ImGui::SetCursorPosY(y0);
        {
            const bool noise = m_statMap == StatMap::Noise;
            const char* lo = noise ? "laut" : "schlecht";
            const char* hi = noise ? "ruhig" : "gut";
            const ImVec2 los = ImGui::CalcTextSize(lo);
            const ImVec2 his = ImGui::CalcTextSize(hi);
            const float barW = 150.0f;
            const float w = los.x + 8.0f + barW + 8.0f + his.x;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(w, rowH));
            ImDrawList* d = ImGui::GetWindowDrawList();
            const float ty = p.y + (rowH - los.y) * 0.5f;
            d->AddText(ImVec2(p.x, ty), ImGui::GetColorU32(kMuted), lo);
            const float bx = p.x + los.x + 8.0f;
            const float by0 = p.y + rowH * 0.5f - 5.0f;
            const float by1 = p.y + rowH * 0.5f + 5.0f;
            constexpr int kSteps = 10;
            for (int i = 0; i < kSteps; ++i) {
                const float a = static_cast<float>(i) / kSteps;
                const float b = static_cast<float>(i + 1) / kSteps;
                const ImU32 ca = ImGui::GetColorU32(valueColor(a));
                const ImU32 cb = ImGui::GetColorU32(valueColor(b));
                d->AddRectFilledMultiColor(ImVec2(bx + barW * a, by0), ImVec2(bx + barW * b + 0.5f, by1), ca, cb, cb, ca);
            }
            d->AddText(ImVec2(bx + barW + 8.0f, ty), ImGui::GetColorU32(kMuted), hi);
        }
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::SetCursorPosY(y0);
        if (iconButton("##mapoff", Icon::Close, false, rowH, "Karte ausblenden")) {
            m_statMap = StatMap::None;
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
    }

    // ---- Gesichter über Häusern ----
    // Karte "Zufriedenheit": über allen Häusern in der Nähe; sonst nur über sehr unglücklichen
    const glm::mat4 viewProj = cameraProjection(camera, windowW / windowH) * cameraView(camera);
    const bool all = m_statMap == StatMap::Happiness;
    const float maxDist = all ? 260.0f : 220.0f;
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const ImU32 paper = ImGui::GetColorU32(rgb(0.98f, 0.97f, 0.95f));
    const ImU32 shadow = IM_COL32(0, 0, 0, 60);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    for (const HouseStats& h : s.houses()) {
        if (!all && (h.happiness >= 0.3f || h.residents == 0)) {
            continue;
        }
        const glm::vec3 top(h.center.x, h.topY + 4.6f, h.center.y);
        const float dist = glm::distance(top, camera.eye);
        if (dist > maxDist) {
            continue;
        }
        const glm::vec4 clip = viewProj * glm::vec4(top, 1.0f);
        if (clip.w <= 0.1f) {
            continue;
        }
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (std::abs(ndc.x) > 1.05f || std::abs(ndc.y) > 1.05f) {
            continue;
        }
        const ImVec2 c((ndc.x * 0.5f + 0.5f) * windowW, (ndc.y * 0.5f + 0.5f) * windowH);
        const float sc = std::clamp(70.0f / dist, 0.5f, 1.05f);
        const float r = 11.0f * sc;
        const ImU32 col = ImGui::GetColorU32(valueColor(h.happiness));
        draw->AddCircleFilled(ImVec2(c.x + 1.0f, c.y + 1.5f), r, shadow, 24);
        draw->AddCircleFilled(c, r, paper, 24);
        drawIcon(draw, h.happiness >= 0.5f ? Icon::Smile : Icon::Frown, c, r * 1.9f, col);
        const float dx = mouse.x - c.x;
        const float dy = mouse.y - c.y;
        if (dx * dx + dy * dy < r * r && !ImGui::GetIO().WantCaptureMouse) {
            // schlechtester Wert als Grund
            int worst = 0;
            for (int i = 1; i < kFactors; ++i) {
                if (h.factors[static_cast<size_t>(i)] < h.factors[static_cast<size_t>(worst)]) {
                    worst = i;
                }
            }
            char buf2[256];
            std::snprintf(buf2, sizeof(buf2), "%d %%, %d Einwohner\nAm meisten fehlt: %s\n%s",
                          static_cast<int>(std::lround(h.happiness * 100.0f)), h.residents,
                          factorName(static_cast<Factor>(worst)), h.reasons[static_cast<size_t>(worst)].c_str());
            tooltip(moodWord(h.happiness), buf2);
        }
    }

    // ---- Meldungen "+4" / "−3" über Häusern (steigen auf und verblassen) ----
    ImFont* bold = g_fontBold ? g_fontBold : ImGui::GetFont();
    for (const MoveEvent& e : s.moveEvents()) {
        const float t = std::clamp(e.age / 4.0f, 0.0f, 1.0f);
        const glm::vec3 pos = e.pos + glm::vec3(0.0f, 2.0f + 5.0f * t, 0.0f);
        const float dist = glm::distance(pos, camera.eye);
        if (dist > 400.0f) {
            continue;
        }
        const glm::vec4 clip = viewProj * glm::vec4(pos, 1.0f);
        if (clip.w <= 0.1f) {
            continue;
        }
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (std::abs(ndc.x) > 1.05f || std::abs(ndc.y) > 1.05f) {
            continue;
        }
        const ImVec2 c((ndc.x * 0.5f + 0.5f) * windowW, (ndc.y * 0.5f + 0.5f) * windowH);
        const float alpha = t < 0.15f ? t / 0.15f : 1.0f - std::max(0.0f, (t - 0.6f) / 0.4f);
        char text[32];
        std::snprintf(text, sizeof(text), e.delta > 0 ? "+%d" : "\xe2\x88\x92%d", std::abs(e.delta));
        const float fs = bold->FontSize * std::clamp(110.0f / dist, 0.8f, 1.25f);
        const ImVec2 ts = bold->CalcTextSizeA(fs, FLT_MAX, 0.0f, text);
        const float iconW = fs * 1.1f;
        const float w = iconW + 4.0f + ts.x;
        const ImVec2 p0(c.x - w * 0.5f - 7.0f, c.y - fs * 0.5f - 4.0f);
        const ImVec2 p1(c.x + w * 0.5f + 7.0f, c.y + fs * 0.5f + 4.0f);
        const ImVec4 col = e.delta > 0 ? rgb(0.18f, 0.62f, 0.30f, alpha) : rgb(0.82f, 0.25f, 0.18f, alpha);
        draw->AddRectFilled(ImVec2(p0.x + 1.0f, p0.y + 1.5f), ImVec2(p1.x + 1.0f, p1.y + 1.5f), IM_COL32(0, 0, 0, static_cast<int>(50 * alpha)), 10.0f);
        draw->AddRectFilled(p0, p1, ImGui::GetColorU32(rgb(0.98f, 0.97f, 0.95f, alpha)), 10.0f);
        drawIcon(draw, Icon::People, ImVec2(p0.x + 7.0f + iconW * 0.5f, c.y), iconW, ImGui::GetColorU32(col));
        draw->AddText(bold, fs, ImVec2(p0.x + 7.0f + iconW + 4.0f, c.y - ts.y * 0.5f), ImGui::GetColorU32(col), text);
    }
    // ---- Anschlüsse an Nachbarstädte: Wegweiser-Schild am Straßen-/Gleisende ----
    if (m_trade != nullptr) {
        ImFont* bold = g_fontBold ? g_fontBold : ImGui::GetFont();
        for (const Connection& c : m_trade->connections()) {
            const glm::vec3 pos(c.pos.x, 6.0f, c.pos.y);
            const float dist = glm::distance(pos, camera.eye);
            const glm::vec4 clip = viewProj * glm::vec4(pos, 1.0f);
            if (dist > 1500.0f || clip.w <= 0.1f) {
                continue;
            }
            const glm::vec3 ndc = glm::vec3(clip) / clip.w;
            if (std::abs(ndc.x) > 1.1f || std::abs(ndc.y) > 1.1f) {
                continue;
            }
            const ImVec2 a((ndc.x * 0.5f + 0.5f) * windowW, (ndc.y * 0.5f + 0.5f) * windowH);
            const std::string text = std::string(c.rail ? "Bahn nach " : "") + c.town;
            const float fs = bold->FontSize;
            const ImVec2 ts = bold->CalcTextSizeA(fs, FLT_MAX, 0.0f, text.c_str());
            const float iconW = fs * 1.2f;
            const ImVec2 p0(a.x - (ts.x + iconW + 22.0f) * 0.5f, a.y - fs - 14.0f);
            const ImVec2 p1(a.x + (ts.x + iconW + 22.0f) * 0.5f, a.y);
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            const ImU32 green = IM_COL32(38, 118, 72, 235);
            dl->AddRectFilled(ImVec2(p0.x + 1.0f, p0.y + 2.0f), ImVec2(p1.x + 1.0f, p1.y + 2.0f), IM_COL32(0, 0, 0, 50), 6.0f);
            dl->AddRectFilled(p0, p1, green, 6.0f);
            dl->AddRect(ImVec2(p0.x + 2.0f, p0.y + 2.0f), ImVec2(p1.x - 2.0f, p1.y - 2.0f), IM_COL32(255, 255, 255, 200), 5.0f, 0, 1.2f);
            drawIcon(dl, c.rail ? Icon::Train : Icon::Signpost, ImVec2(p0.x + 8.0f + iconW * 0.5f, (p0.y + p1.y) * 0.5f), iconW,
                     IM_COL32(255, 255, 255, 255));
            dl->AddText(bold, fs, ImVec2(p0.x + 12.0f + iconW, (p0.y + p1.y) * 0.5f - ts.y * 0.5f), IM_COL32(255, 255, 255, 255),
                        text.c_str());
        }
    }

    // ---- Bürger-Meldungen: Sprechblasen über Häusern (Klick: Kamera dorthin) ----
    {
        ImFont* font = ImGui::GetFont();
        int idx = 0;
        for (const CitizenNote& n : s.notes()) {
            ++idx;
            const float rise = std::min(n.age / 0.4f, 1.0f);
            const glm::vec3 pos = n.pos + glm::vec3(0.0f, 1.5f * rise, 0.0f);
            const float dist = glm::distance(pos, camera.eye);
            if (dist > 700.0f) {
                continue;
            }
            const glm::vec4 clip = viewProj * glm::vec4(pos, 1.0f);
            if (clip.w <= 0.1f) {
                continue;
            }
            const glm::vec3 ndc = glm::vec3(clip) / clip.w;
            if (std::abs(ndc.x) > 1.1f || std::abs(ndc.y) > 1.1f) {
                continue;
            }
            const ImVec2 tip((ndc.x * 0.5f + 0.5f) * windowW, (ndc.y * 0.5f + 0.5f) * windowH);
            const float alpha = std::clamp(std::min(n.age / 0.4f, (kNoteLife - n.age) / 1.5f), 0.0f, 1.0f);
            // Rundes Symbol (Farbe = Art), Text erst beim Darüberfahren als Pille daneben
            const float scale = std::clamp(160.0f / dist, 0.8f, 1.15f);
            const float rad = 15.0f * scale;
            const ImVec2 c(tip.x, tip.y - rad - 6.0f * scale);
            const Icon icon = noteIcon(n.topic);
            const ImVec4 accent = n.kind == NoteKind::Complaint ? rgb(0.91f, 0.36f, 0.30f, alpha)
                                  : n.kind == NoteKind::Warning ? rgb(0.96f, 0.62f, 0.16f, alpha)
                                                                : rgb(0.27f, 0.58f, 0.92f, alpha);
            // unsichtbares Fenster über dem Symbol: fängt die Maus (Klick springt zum Haus)
            char wid[32];
            std::snprintf(wid, sizeof(wid), "##note%d", idx);
            ImGui::SetNextWindowPos(ImVec2(c.x - rad, c.y - rad));
            ImGui::SetNextWindowSize(ImVec2(rad * 2.0f, rad * 2.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            bool hovered = false;
            if (ImGui::Begin(wid, nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus)) {
                if (ImGui::InvisibleButton("##hit", ImVec2(rad * 2.0f, rad * 2.0f))) {
                    m_jump = n.pos;
                    m_hasJump = true;
                }
                hovered = ImGui::IsItemHovered();
                if (hovered) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                }
            }
            ImGui::End();
            ImGui::PopStyleVar();
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            const float r = hovered ? rad * 1.12f : rad;
            const ImU32 col = ImGui::GetColorU32(accent);
            // weicher Schatten, kleine Spitze nach unten, Kreis in der Farbe der Art, weißes Symbol
            dl->AddCircleFilled(ImVec2(c.x, c.y + 2.5f), r + 1.5f, IM_COL32(0, 0, 0, static_cast<int>(40 * alpha)), 32);
            dl->AddTriangleFilled(ImVec2(c.x - r * 0.38f, c.y + r * 0.8f), ImVec2(c.x + r * 0.38f, c.y + r * 0.8f),
                                  ImVec2(c.x, c.y + r + 6.0f * scale), col);
            dl->AddCircleFilled(c, r, col, 32);
            drawIcon(dl, icon, c, r * 1.15f, ImGui::GetColorU32(rgb(1.0f, 1.0f, 1.0f, alpha)));
            if (hovered) {
                const float fs = font->FontSize;
                const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, n.text.c_str());
                const ImVec2 q0(c.x + r + 8.0f, c.y - ts.y * 0.5f - 7.0f);
                const ImVec2 q1(q0.x + ts.x + 24.0f, c.y + ts.y * 0.5f + 7.0f);
                ImDrawList* fg = ImGui::GetForegroundDrawList();
                fg->AddRectFilled(ImVec2(q0.x, q0.y + 2.0f), ImVec2(q1.x, q1.y + 2.0f), IM_COL32(0, 0, 0, 38), 999.0f);
                fg->AddRectFilled(q0, q1, IM_COL32(255, 255, 255, 245), 999.0f);
                fg->AddText(font, fs, ImVec2(q0.x + 12.0f, c.y - ts.y * 0.5f), IM_COL32(40, 40, 46, 255), n.text.c_str());
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Haushalt: Einnahmen und Ausgaben pro Minute, Steuersätze, Kredite
// ---------------------------------------------------------------------------
void Ui::drawBudgetWindow() {
    if (!m_budgetOpen || !m_statsEdit) {
        return;
    }
    CityStats& s = *m_statsEdit;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f - 250.0f, vp->WorkPos.y + 70.0f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(400.0f, 0.0f), ImVec2(400.0f, vp->WorkSize.y - kTopGap - kBottomGap));
    ImGui::Begin("Haushalt", nullptr,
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
        title("Haushalt");
        ImGui::SetCursorPos(ImVec2(right - 30.0f, y));
        if (iconButton("##budgetclose", Icon::Close, false, 30.0f, "Schließen")) {
            m_budgetOpen = false;
        }
    }
    if (s.sandbox()) {
        hint("Sandkasten: unbegrenztes Geld, nichts kostet etwas.");
    }
    const CityStats::BudgetLines& b = s.budget();
    const auto row = [&](const char* name, double perMin, bool expense) {
        ImGui::TextUnformatted(name);
        const std::string v = (expense && perMin > 0.5 ? "\xe2\x88\x92" : "") + euro(perMin);
        ImGui::SameLine(right - ImGui::CalcTextSize(v.c_str()).x);
        ImGui::PushStyleColor(ImGuiCol_Text, expense ? rgb(0.78f, 0.25f, 0.18f) : rgb(0.18f, 0.55f, 0.28f));
        ImGui::TextUnformatted(v.c_str());
        ImGui::PopStyleColor();
    };
    label("Einnahmen pro Minute");
    row("Steuern Einwohner", b.residential, false);
    row("Steuern Läden und Büros", b.commercial, false);
    row("Steuern Industrie", b.industrial, false);
    if (b.aid > 0.5) {
        row("Starthilfe", b.aid, false);
    }
    if (b.trade > 0.5) {
        row("Handel und Touristen", b.trade, false);
    }
    ImGui::Spacing();
    label("Ausgaben pro Minute");
    row("Öffentliche Gebäude", b.services, true);
    row("Kraftwerke, Wasser, Müll, Leitungen", b.utilities, true);
    row("Straßen", b.roads, true);
    row("Kreditraten", b.loans, true);
    if (b.imports > 0.5) {
        row("Wareneinkauf (Nachbarst\xc3\xa4" "dte)", b.imports, true);
    }
    ImGui::Separator();
    {
        const double net = b.income() - b.expenses();
        ImGui::TextUnformatted("Bilanz pro Minute");
        const std::string v = (net >= 0.0 ? "+" : "") + euro(net);
        ImGui::SameLine(right - ImGui::CalcTextSize(v.c_str()).x);
        ImGui::PushStyleColor(ImGuiCol_Text, net >= 0.0 ? rgb(0.18f, 0.55f, 0.28f) : rgb(0.78f, 0.25f, 0.18f));
        ImGui::TextUnformatted(v.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    label("Steuersätze");
    const char* names[] = {"Wohnen", "Gewerbe", "Industrie"};
    for (int i = 0; i < 3; ++i) {
        const auto t = static_cast<CityStats::Tax>(i);
        float v = s.taxRate(t);
        ImGui::PushID(i);
        ImGui::SetNextItemWidth(right - 90.0f);
        if (ImGui::SliderFloat("##tax", &v, 0.0f, 20.0f, "")) {
            s.setTaxRate(t, std::round(v));
        }
        ImGui::SameLine();
        ImGui::Text("%s  %.0f %%", names[i], s.taxRate(t)); // Wert neben dem Namen, nicht unter dem Griff
        ImGui::PopID();
    }
    hint("Über 9 % bringt mehr Geld, macht die Leute aber unzufrieden.");
    ImGui::Spacing();
    label("Kredite (10 % Zinsen)");
    hint("Die Raten sind nie höher als ein Viertel der Einnahmen.");
    const std::vector<CityStats::Loan>& loans = s.loans();
    for (size_t i = 0; i < loans.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        const std::string txt = euro(loans[i].amount) + ": noch " + euro(loans[i].remaining) + " (" + euro(loans[i].perMinute * s.loanScale()) + "/min)";
        ImGui::TextUnformatted(txt.c_str());
        ImGui::SameLine(right - 110.0f);
        if (ImGui::SmallButton("Zurückzahlen") && !s.repayLoan(i)) {
            g_moneyFlash = "Nicht genug Geld zum Zurückzahlen";
            g_moneyFlashTime = ImGui::GetTime();
        }
        ImGui::PopID();
    }
    if (!s.sandbox() && static_cast<int>(loans.size()) < CityStats::kMaxLoans) {
        for (double amount : {10000.0, 25000.0, 50000.0}) {
            ImGui::PushID(static_cast<int>(amount));
            const std::string t = euro(amount) + " leihen";
            if (ImGui::Button(t.c_str())) {
                s.takeLoan(amount);
            }
            ImGui::PopID();
            ImGui::SameLine();
        }
        ImGui::NewLine();
    }
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Statistik: Verläufe als Liniendiagramme
// ---------------------------------------------------------------------------
void Ui::drawHistoryWindow() {
    if (!m_historyOpen || !m_stats) {
        return;
    }
    const std::vector<CityStats::HistoryPoint>& h = m_stats->history();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f + 230.0f, vp->WorkPos.y + 70.0f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(420.0f, 0.0f), ImVec2(420.0f, vp->WorkSize.y - kTopGap - kBottomGap));
    ImGui::Begin("Statistik", nullptr,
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
        title("Statistik");
        ImGui::SetCursorPos(ImVec2(right - 30.0f, y));
        if (iconButton("##histclose", Icon::Close, false, 30.0f, "Schließen")) {
            m_historyOpen = false;
        }
    }
    if (h.size() < 2) {
        hint("Noch zu wenig Daten: alle paar Sekunden kommt ein Punkt dazu.");
        ImGui::End();
        return;
    }
    {
        const float span = h.back().time - h.front().time;
        char buf[64];
        std::snprintf(buf, sizeof(buf), span < 90.0f ? "Letzte Spielminute" : "Letzte %.0f Spielminuten", std::max(1.0f, span / 60.0f));
        hint(buf);
    }
    struct Series {
        float (*get)(const CityStats::HistoryPoint&);
        ImVec4 color;
    };
    const auto chart = [&](const char* name, std::initializer_list<Series> series, const char* fmt, float scale) {
        label(name);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = right - ImGui::GetCursorPosX();
        const float ht = 70.0f;
        ImGui::Dummy(ImVec2(w, ht));
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(p, ImVec2(p.x + w, p.y + ht), ImGui::GetColorU32(rgb(0.95f, 0.94f, 0.92f)), 8.0f);
        float lo = 1e30f, hi = -1e30f;
        for (const Series& s : series) {
            for (const auto& pt : h) {
                lo = std::min(lo, s.get(pt));
                hi = std::max(hi, s.get(pt));
            }
        }
        if (hi - lo < 1e-3f) {
            hi = lo + 1.0f;
        }
        const float t0 = h.front().time, t1 = std::max(h.back().time, t0 + 1.0f);
        for (const Series& s : series) {
            std::vector<ImVec2> pts;
            for (const auto& pt : h) {
                pts.emplace_back(p.x + 6.0f + (pt.time - t0) / (t1 - t0) * (w - 12.0f),
                                 p.y + ht - 6.0f - (s.get(pt) - lo) / (hi - lo) * (ht - 12.0f));
            }
            d->AddPolyline(pts.data(), static_cast<int>(pts.size()), ImGui::GetColorU32(s.color), 0, 2.0f);
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), fmt, hi * scale);
        d->AddText(ImVec2(p.x + 8.0f, p.y + 3.0f), ImGui::GetColorU32(kMuted), buf);
        std::snprintf(buf, sizeof(buf), fmt, lo * scale);
        d->AddText(ImVec2(p.x + 8.0f, p.y + ht - ImGui::GetTextLineHeight() - 3.0f), ImGui::GetColorU32(kMuted), buf);
        ImGui::Spacing();
    };
    const ImVec4 blue = rgb(0.25f, 0.45f, 0.80f), green = rgb(0.20f, 0.62f, 0.32f), red = rgb(0.82f, 0.28f, 0.20f),
                 gold = rgb(0.80f, 0.60f, 0.12f);
    chart("Einwohner", {{[](const CityStats::HistoryPoint& p) { return p.population; }, blue}}, "%.0f", 1.0f);
    chart("Stadtkasse (€)", {{[](const CityStats::HistoryPoint& p) { return p.money; }, gold}}, "%.0f", 1.0f);
    chart("Zufriedenheit (%)", {{[](const CityStats::HistoryPoint& p) { return p.happiness; }, green}}, "%.0f", 100.0f);
    chart("Arbeitsplätze (grün) / Arbeitende (blau)",
          {{[](const CityStats::HistoryPoint& p) { return p.jobs; }, green},
           {[](const CityStats::HistoryPoint& p) { return p.workers; }, blue}},
          "%.0f", 1.0f);
    chart("Einnahmen (grün) / Ausgaben (rot) pro Minute",
          {{[](const CityStats::HistoryPoint& p) { return p.income; }, green},
           {[](const CityStats::HistoryPoint& p) { return p.expenses; }, red}},
          "%.0f", 1.0f);
    ImGui::End();
}


// ---------------------------------------------------------------------------
// Stadtteile: Rand und Name auf der Karte, Fenster des ausgewählten Stadtteils
// ---------------------------------------------------------------------------
void Ui::drawDistricts(BuildTools& tools, Districts& districts, const Camera& camera, float windowW, float windowH,
                       float viewDistance, const std::function<float(glm::vec2)>& ground) {
    windowW /= m_uiScale; // vergrößerte Oberfläche: in logischen Punkten rechnen
    windowH /= m_uiScale;
    const uint32_t sel = districts.get(tools.selectedDistrict()) ? tools.selectedDistrict() : 0;
    if (sel == 0 && tools.selectedDistrict() != 0) {
        tools.selectDistrict(0);
    }
    const bool toolOn = tools.tool() == Tool::District;
    // Sichtbar beim Rauszoomen (weich eingeblendet), im Stadtteil-Werkzeug und für den ausgewählten immer
    const float fade = std::clamp((viewDistance - 140.0f) / 80.0f, 0.0f, 1.0f);
    const glm::mat4 viewProj = cameraProjection(camera, windowW / windowH) * cameraView(camera);
    const auto project = [&](glm::vec3 p, ImVec2& out) {
        const glm::vec4 clip = viewProj * glm::vec4(p, 1.0f);
        if (clip.w <= 0.1f) {
            return false;
        }
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        out = ImVec2((ndc.x * 0.5f + 0.5f) * windowW, (ndc.y * 0.5f + 0.5f) * windowH);
        return std::abs(ndc.x) < 1.6f && std::abs(ndc.y) < 1.6f;
    };
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    ImFont* bold = g_fontBold ? g_fontBold : ImGui::GetFont();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    // Kleinere Stadtteile zuerst: ihr Schild bleibt an seinem Platz, größere weichen aus
    std::vector<uint32_t> order;
    for (const auto& entry : districts.all()) {
        order.push_back(entry.first);
    }
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return districts.area(a) < districts.area(b); });
    std::vector<std::pair<ImVec2, ImVec2>> placed; // schon gezeichnete Schilder
    for (const uint32_t id : order) {
        const District& d = *districts.get(id);
        const float alpha = (toolOn || id == sel) ? 1.0f : fade;
        if (alpha <= 0.01f) {
            continue;
        }
        const ImVec4 c = rgb(d.color.r, d.color.g, d.color.b, alpha);
        const ImU32 col = ImGui::GetColorU32(c);
        const ImU32 shade = IM_COL32(255, 255, 255, static_cast<int>(150 * alpha));
        const float width = id == sel ? 4.0f : 2.6f;
        // Rand: gestrichelt über dem Boden (alle ~3 m ein Punkt, jeder zweite Abschnitt gezeichnet)
        const auto ring = [&](const Polyline& poly, bool hole) {
            int k = 0;
            for (size_t i = 0; i < poly.size(); ++i) {
                const glm::vec2 a = poly[i];
                const glm::vec2 b = poly[(i + 1) % poly.size()];
                const float len = glm::distance(a, b);
                const float step = std::max(2.0f, viewDistance * 0.012f);
                const int n = std::max(1, static_cast<int>(len / step));
                for (int s = 0; s < n; ++s, ++k) {
                    if (k % 2 == 1) {
                        continue;
                    }
                    const glm::vec2 p0 = a + (b - a) * (static_cast<float>(s) / static_cast<float>(n));
                    const glm::vec2 p1 = a + (b - a) * (static_cast<float>(s + 1) / static_cast<float>(n));
                    ImVec2 s0, s1;
                    if (project(glm::vec3(p0.x, ground(p0) + 0.6f, p0.y), s0) &&
                        project(glm::vec3(p1.x, ground(p1) + 0.6f, p1.y), s1)) {
                        draw->AddLine(s0, s1, shade, width + 2.5f);
                        draw->AddLine(s0, s1, col, hole ? width * 0.7f : width);
                    }
                }
            }
        };
        for (const Polyline& part : d.parts) {
            ring(part, false);
        }
        for (const Polyline& h : d.holes) {
            ring(h, true);
        }
        // Name groß in der Mitte, darunter die Regeln als kleine Symbole
        const glm::vec2 lp = districts.labelPos(id);
        ImVec2 at;
        if (!project(glm::vec3(lp.x, ground(lp) + 2.0f, lp.y), at)) {
            continue;
        }
        const float size = std::clamp(30.0f * std::sqrt(std::max(districts.area(id), 1.0f)) / std::max(viewDistance, 40.0f), 26.0f, 56.0f);
        const ImVec2 ts = bold->CalcTextSizeA(size, FLT_MAX, 0.0f, d.name.c_str());
        int ruleCount = 0;
        for (int b = 0; b < kDistrictRules; ++b) {
            ruleCount += (d.rules >> b) & 1;
        }
        const float iconS = size * 0.8f;
        const float boxW = std::max(ts.x, static_cast<float>(ruleCount) * (iconS + 4.0f)) + 20.0f;
        const float boxH = ts.y + (ruleCount > 0 ? iconS + 6.0f : 0.0f) + 8.0f;
        // Ausweichen: abwechselnd nach unten/oben versetzen, bis kein schon gezeichnetes Schild überdeckt wird
        {
            const float baseY = at.y;
            for (int k = 0; k < 24; ++k) {
                const float step = static_cast<float>((k + 1) / 2) * (boxH + 6.0f);
                const float off = k == 0 ? 0.0f : (k % 2 == 1 ? step : -step);
                const float y0 = baseY + off - ts.y * 0.5f - 4.0f;
                bool hit = false;
                for (const auto& [p0, p1] : placed) {
                    hit = hit || (at.x - boxW * 0.5f < p1.x + 4.0f && at.x + boxW * 0.5f > p0.x - 4.0f &&
                                  y0 < p1.y + 4.0f && y0 + boxH > p0.y - 4.0f);
                }
                if (!hit) {
                    at.y = baseY + off;
                    break;
                }
            }
        }
        const ImVec2 tp(at.x - ts.x * 0.5f, at.y - ts.y * 0.5f);
        const ImVec2 b0(at.x - boxW * 0.5f, tp.y - 4.0f);
        const ImVec2 b1(at.x + boxW * 0.5f, b0.y + boxH);
        placed.emplace_back(b0, b1);
        draw->AddRectFilled(b0, b1, ImGui::GetColorU32(rgb(0.985f, 0.98f, 0.975f, 0.80f * alpha)), 8.0f);
        draw->AddRect(b0, b1, col, 8.0f, 0, id == sel ? 3.0f : 1.5f);
        draw->AddText(bold, size, tp, ImGui::GetColorU32(rgb(0.20f, 0.21f, 0.25f, alpha)), d.name.c_str());
        float ix = at.x - static_cast<float>(ruleCount) * (iconS + 4.0f) * 0.5f + iconS * 0.5f;
        const Icon ruleIcons[kDistrictRules] = {Icon::Speed30, Icon::NoThrough, Icon::NoSmoking, Icon::NightQuiet};
        for (int b = 0; b < kDistrictRules; ++b) {
            if ((d.rules >> b) & 1) {
                drawIcon(draw, ruleIcons[b], ImVec2(ix, tp.y + ts.y + 3.0f + iconS * 0.5f), iconS, col);
                ix += iconS + 4.0f;
            }
        }
        // Name anklicken = auswählen (unsichtbares Fenster fängt den Klick, damit das Werkzeug ihn nicht bekommt)
        const bool hover = mouse.x >= b0.x && mouse.x <= b1.x && mouse.y >= b0.y && mouse.y <= b1.y;
        if (hover && alpha > 0.5f && !tools.drawingNow()) {
            char wid[32];
            std::snprintf(wid, sizeof(wid), "##districtlabel%u", id);
            ImGui::SetNextWindowPos(b0);
            ImGui::SetNextWindowSize(ImVec2(b1.x - b0.x, b1.y - b0.y));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            ImGui::Begin(wid, nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
            if (ImGui::InvisibleButton("##pick", ImVec2(b1.x - b0.x, b1.y - b0.y))) {
                tools.selectDistrict(id);
            }
            if (ImGui::IsItemHovered()) {
                char tip[160];
                std::snprintf(tip, sizeof(tip), "%.1f ha  ·  anklicken = Name und Regeln", districts.area(id) / 10000.0f);
                tooltip(d.name.c_str(), tip);
            }
            ImGui::End();
            ImGui::PopStyleVar();
        }
    }

    // ---- Fenster des ausgewählten Stadtteils ----
    const District* d = districts.get(sel);
    if (d == nullptr) {
        m_districtNameFor = 0;
        return;
    }
    if (m_districtNameFor != sel) {
        m_districtNameFor = sel;
        std::snprintf(m_districtName, sizeof(m_districtName), "%s", d->name.c_str());
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float width = 300.0f;
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + 16.0f, vp->WorkPos.y + 120.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, vp->WorkSize.y));
    ImGui::Begin("Stadtteil", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        softShadow(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), ImGui::GetStyle().WindowRounding);
    }
    const float right = ImGui::GetWindowContentRegionMax().x;
    const float y0 = ImGui::GetCursorPosY();
    drawIcon(ImGui::GetWindowDrawList(), Icon::District,
             ImVec2(ImGui::GetCursorScreenPos().x + 15.0f, ImGui::GetCursorScreenPos().y + 15.0f), 26.0f,
             ImGui::GetColorU32(rgb(d->color.r, d->color.g, d->color.b)));
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + 36.0f, y0 + 2.0f));
    ImGui::SetNextItemWidth(right - 36.0f - 40.0f - ImGui::GetCursorPosX() + 36.0f);
    if (ImGui::InputText("##districtname", m_districtName, sizeof(m_districtName))) {
        if (m_districtName[0] != '\0') {
            districts.rename(sel, m_districtName);
        }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        tooltip("Name", "Anklicken und tippen zum Umbenennen");
    }
    ImGui::SetCursorPos(ImVec2(right - 30.0f, y0));
    if (iconButton("##close", Icon::Close, false, 30.0f, "Schließen", "Esc")) {
        tools.selectDistrict(0);
    }
    ImGui::Spacing();
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%.1f ha", districts.area(sel) / 10000.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextUnformatted(buf);
    ImGui::PopStyleColor();
    ImGui::Spacing();
    // Regeln: Symbol-Knöpfe zum Umschalten
    const Icon ruleIcons[kDistrictRules] = {Icon::Speed30, Icon::NoThrough, Icon::NoSmoking, Icon::NightQuiet};
    for (int b = 0; b < kDistrictRules; ++b) {
        if (b > 0) {
            ImGui::SameLine(0.0f, 8.0f);
        }
        const bool on = (d->rules >> b) & 1;
        ImGui::PushID(b);
        const std::string tipTitle = std::string(districtRuleName(b)) + (on ? ": an" : ": aus");
        if (iconButton("##rule", ruleIcons[b], on, 48.0f, tipTitle.c_str(), districtRuleDetail(b), false, true, true)) {
            districts.setRules(sel, static_cast<uint8_t>(d->rules ^ (1u << b)));
        }
        ImGui::PopID();
    }
    ImGui::Spacing();
    ImGui::Spacing();
    // Überlappungen: einem zuordnen; Löschen
    const std::vector<uint32_t> over = districts.overlaps(sel);
    std::string overTip = "Überschneidet sich mit: ";
    for (size_t i = 0; i < over.size(); ++i) {
        const District* o = districts.get(over[i]);
        overTip += (i > 0 ? ", " : "") + (o ? o->name : std::string("?"));
    }
    overTip += "\nDort gelten bisher die Regeln beider. Anklicken: die Überschneidung gehört nur noch zu diesem Stadtteil";
    if (iconButton("##claim", Icon::Claim, false, 40.0f, "Überschneidung diesem Stadtteil zuordnen",
                   over.empty() ? "Keine Überschneidung mit anderen Stadtteilen" : overTip.c_str(), false, !over.empty(), true)) {
        districts.claimOverlaps(sel);
    }
    ImGui::SameLine(0.0f, 8.0f);
    if (iconButton("##deldistrict", Icon::Trash, false, 40.0f, "Stadtteil auflösen", "Grenze, Name und Regeln entfernen (kostenlos)",
                   false, true, true)) {
        districts.remove(sel);
        tools.selectDistrict(0);
    }
    ImGui::End();
}


// Werkzeugreihe "Nahverkehr": Busbahnhof (Fläche), Haltestelle, Linie, Entfernen; darüber die Linienliste
void Ui::transitTray(BuildTools& tools, bool& firstTool) {
    const auto tool = [&](const char* id, Icon icon, bool on, const char* name, const char* detail) {
        if (!firstTool) {
            ImGui::SameLine();
        }
        firstTool = false;
        return iconButton(id, icon, on, kToolSize, name, detail);
    };
    const bool transitTool = tools.tool() == Tool::Transit;
    if (tool("##busdepot", Icon::BusDepot, tools.civic() == CivicType::BusDepot, civicInfo(CivicType::BusDepot).name,
             "Fläche markieren wie ein Grundstück\nGrößere Fläche = mehr Busse  ·  Ausbaustufe = bessere Busse, mehr Fahrgeld")) {
        tools.setCivic(CivicType::BusDepot);
        m_lastTool = static_cast<int>(tools.tool());
    }
    if (tool("##busstop", Icon::BusStop, transitTool && tools.transitMode() == BuildTools::TransitMode::Stop,
             "Bushaltestelle", "An den Straßenrand klicken\nDie Straßenseite bestimmt die Fahrtrichtung der Busse")) {
        tools.setTransitTool(BuildTools::TransitMode::Stop);
        m_lastTool = static_cast<int>(tools.tool());
    }
    if (tool("##busline", Icon::BusLine, transitTool && tools.transitMode() == BuildTools::TransitMode::Line,
             "Neue Buslinie", "Busbahnhof anklicken, dann die Haltestellen der Reihe nach\nErste Haltestelle nochmal "
                              "oder Enter = Ring schließen  ·  Busse fahren im Kreis")) {
        tools.setTransitTool(BuildTools::TransitMode::Line);
        m_lastTool = static_cast<int>(tools.tool());
    }
    if (tool("##busstopdel", Icon::Eraser, transitTool && tools.transitMode() == BuildTools::TransitMode::Erase,
             "Haltestelle entfernen", "Haltestelle anklicken")) {
        tools.setTransitTool(BuildTools::TransitMode::Erase);
        m_lastTool = static_cast<int>(tools.tool());
    }
    // Straßenbahn: Betriebshof, Gleise in die Fahrbahn legen / entfernen
    ImGui::SameLine();
    vSeparator(kToolSize);
    if (tool("##tramdepot", Icon::Tram, tools.civic() == CivicType::TramDepot, civicInfo(CivicType::TramDepot).name,
             "Fläche markieren wie ein Grundstück\nEine Linie ab hier fährt mit Straßenbahnen (nur auf Gleisen)\n"
             "Größere Fläche = mehr Bahnen  ·  Ausbaustufe = mehr Fahrgeld")) {
        tools.setCivic(CivicType::TramDepot);
        m_lastTool = static_cast<int>(tools.tool());
    }
    const bool rails = tools.tool() == Tool::Utility && tools.utilityBit() == RoadNetwork::kUtilityTram;
    if (tool("##tramrails", Icon::Rails, rails && !tools.utilityErase(), "Straßenbahngleise",
             "Über Straßen ziehen: Gleise in die Fahrbahn (25 €/m)\nDie Bahn kann nicht wenden: Linie als Ring "
             "über Kreuzungen planen")) {
        tools.setUtilityTool(RoadNetwork::kUtilityTram, false);
        m_lastTool = static_cast<int>(tools.tool());
    }
    if (tool("##tramrailsdel", Icon::Eraser, rails && tools.utilityErase(), "Gleise entfernen", "Über Straßen ziehen")) {
        tools.setUtilityTool(RoadNetwork::kUtilityTram, true);
        m_lastTool = static_cast<int>(tools.tool());
    }
    // Eisenbahn: Bahnhof, Gleise, Gleise entfernen
    ImGui::SameLine();
    vSeparator(kToolSize);
    if (tool("##trainstation", Icon::Train, tools.civic() == CivicType::TrainStation, civicInfo(CivicType::TrainStation).name,
             "Fläche neben ein Bahngleis zeichnen (Straße vorn, Gleis hinten)\nZuglinie: Linien-Werkzeug, Bahnhöfe der Reihe nach "
             "anklicken  ·  der Zug pendelt\nAusbaustufe = mehr Fahrgeld")) {
        tools.setCivic(CivicType::TrainStation);
        m_lastTool = static_cast<int>(tools.tool());
    }
    if (tool("##railtrack", Icon::Rails, transitTool && tools.transitMode() == BuildTools::TransitMode::Rail, "Bahngleis",
             "Punkte setzen wie bei Straßen, Doppelklick/Enter = bauen (60 €/m)\nQuer über eine Straße = Bahnübergang mit "
             "Schranke  ·  Gleisenden fangen")) {
        tools.setTransitTool(BuildTools::TransitMode::Rail);
        m_lastTool = static_cast<int>(tools.tool());
    }
    if (tool("##railerase", Icon::Eraser, transitTool && tools.transitMode() == BuildTools::TransitMode::RailErase,
             "Bahngleis entfernen", "Gleis anklicken")) {
        tools.setTransitTool(BuildTools::TransitMode::RailErase);
        m_lastTool = static_cast<int>(tools.tool());
    }
    if (m_railway) { // Zuglinien
        uint32_t removeTrain = 0;
        for (const auto& [id, line] : m_railway->lines()) {
            ImGui::SameLine();
            ImGui::PushID(static_cast<int>(id) + 100000);
            ImGui::BeginGroup();
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRectFilled(p0, ImVec2(p0.x + 14.0f, p0.y + kToolSize),
                                                      ImGui::ColorConvertFloat4ToU32(toIm(lineColor(line.color))), 4.0f);
            ImGui::Dummy(ImVec2(16.0f, kToolSize));
            ImGui::SameLine(0.0f, 4.0f);
            ImGui::BeginGroup();
            ImGui::Text("Zug %u", static_cast<unsigned>(id));
            ImGui::TextDisabled("%zu Bahnhöfe", line.stations.size());
            ImGui::EndGroup();
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%zu Bahnhöfe, %d Zug\n%.0f Fahrgäste bisher\nRechtsklick = Linie löschen", line.stations.size(),
                                  m_railway->trainsOn(id), line.riders);
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                removeTrain = id;
            }
            ImGui::PopID();
        }
        if (removeTrain != 0) {
            m_railway->removeLine(removeTrain);
        }
    }
    if (!m_transit || m_transit->lines().empty()) {
        return;
    }
    // Linien: Farbkarte je Linie (Busse, Fahrgäste), Papierkorb löscht
    ImGui::SameLine();
    vSeparator(kToolSize);
    uint32_t remove = 0;
    for (const auto& [id, line] : m_transit->lines()) {
        ImGui::SameLine();
        ImGui::PushID(static_cast<int>(id));
        ImGui::BeginGroup();
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const glm::vec3 c = lineColor(line.color);
        dl->AddRectFilled(p0, ImVec2(p0.x + 14.0f, p0.y + kToolSize), ImGui::ColorConvertFloat4ToU32(toIm(c)), 4.0f);
        ImGui::Dummy(ImVec2(16.0f, kToolSize));
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::BeginGroup();
        ImGui::Text("Linie %u", static_cast<unsigned>(id));
        ImGui::TextDisabled("%zu Halte · %zu Busse", line.stops.size(), line.buses.size());
        ImGui::EndGroup();
        ImGui::EndGroup();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%zu Haltestellen, %zu Busse unterwegs\n%.0f Fahrgäste bisher\nRechtsklick = Linie löschen",
                              line.stops.size(), line.buses.size(), line.riders);
        }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            remove = id;
        }
        ImGui::PopID();
    }
    if (remove != 0) {
        m_transit->removeLine(remove);
    }
}

// Verlauf der Bürger-Meldungen (Klick: Kamera zum Haus)
void Ui::drawNotesWindow() {
    if (!m_notesOpen || !m_stats) {
        return;
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f + 230.0f, vp->WorkPos.y + 70.0f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(360.0f, 0.0f), ImVec2(360.0f, vp->WorkSize.y - kTopGap - kBottomGap));
    ImGui::Begin("Meldungen", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    title("Meldungen");
    const float now = m_stats->clock();
    int i = 0;
    for (const CitizenNote& n : m_stats->noteLog()) {
        if (++i > 15) {
            break;
        }
        char buf[160];
        std::snprintf(buf, sizeof(buf), "      %s  (vor %.0f min)##n%d", n.text.c_str(), std::max(0.0f, (now - n.stamp) / 60.0f), i);
        const ImVec2 rowPos = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::Selectable(buf);
        const ImVec4 accent = n.kind == NoteKind::Complaint ? rgb(0.82f, 0.30f, 0.22f, 1.0f)
                              : n.kind == NoteKind::Warning ? rgb(0.88f, 0.56f, 0.10f, 1.0f)
                                                            : rgb(0.22f, 0.52f, 0.80f, 1.0f);
        const float rowH = ImGui::GetTextLineHeight();
        drawIcon(ImGui::GetWindowDrawList(), noteIcon(n.topic), ImVec2(rowPos.x + rowH * 0.6f, rowPos.y + rowH * 0.5f), rowH,
                 ImGui::GetColorU32(accent));
        if (clicked) {
            m_jump = n.pos;
            m_hasJump = true;
        }
    }
    ImGui::End();
}

// Handel mit den Nachbarstädten: Anschlüsse, Waren, Pendler, Touristen
void Ui::drawTradeWindow() {
    if (!m_tradeOpen || m_trade == nullptr) {
        return;
    }
    if (!m_trade->connected()) {
        m_tradeOpen = false;
        return;
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f - 250.0f, vp->WorkPos.y + 70.0f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(340.0f, 0.0f), ImVec2(340.0f, vp->WorkSize.y - kTopGap - kBottomGap));
    ImGui::Begin("Handel", nullptr,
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
        title("Handel");
        ImGui::SetCursorPos(ImVec2(right - 30.0f, y));
        if (iconButton("##tradeclose", Icon::Close, false, 30.0f, "Schlie\xc3\x9f" "en")) {
            m_tradeOpen = false;
        }
    }
    const auto line = [&](const char* name, const std::string& value, ImVec4 col) {
        ImGui::TextUnformatted(name);
        ImGui::SameLine(right - ImGui::CalcTextSize(value.c_str()).x);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::TextUnformatted(value.c_str());
        ImGui::PopStyleColor();
    };
    const ImVec4 green = rgb(0.18f, 0.55f, 0.28f);
    const ImVec4 red = rgb(0.78f, 0.25f, 0.18f);
    const ImVec4 grey = rgb(0.35f, 0.35f, 0.38f);
    label("Nachbarst\xc3\xa4" "dte");
    for (const Connection& c : m_trade->connections()) {
        line(c.town.c_str(), c.rail ? "Bahn" : "Stra\xc3\x9f" "e", grey);
    }
    const TradeStats& s = m_trade->stats;
    char buf[64];
    ImGui::Spacing();
    label("Waren pro Minute");
    std::snprintf(buf, sizeof(buf), "%.0f  (+%s)", s.exportUnits, euro(s.exportPerMin).c_str());
    line("Verkauft", buf, green);
    std::snprintf(buf, sizeof(buf), "%.0f  (\xe2\x88\x92%s)", s.importUnits, euro(s.importPerMin).c_str());
    line("Eingekauft", buf, s.importUnits > 0.5 ? red : grey);
    ImGui::Spacing();
    label("Pendler");
    line("Arbeiten drau\xc3\x9f" "en", std::to_string(s.commutersOut), grey);
    line("Kommen zur Arbeit", std::to_string(s.commutersIn), grey);
    ImGui::Spacing();
    label("Touristen");
    std::snprintf(buf, sizeof(buf), "%d  (+%s)", s.tourists, euro(s.touristPerMin).c_str());
    line("Hotelg\xc3\xa4" "ste", buf, s.tourists > 0 ? green : grey);
    if (s.tourists == 0) {
        hint("Hotels im Gewerbegebiet holen G\xc3\xa4" "ste. Kultur und Natur machen die Stadt beliebter.");
    }
    ImGui::End();
}

} // namespace tt
