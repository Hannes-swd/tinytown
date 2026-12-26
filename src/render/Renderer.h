#pragma once

#include "render/GpuResources.h"
#include "render/RenderTypes.h"

#include <vulkan/vulkan.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <span>
#include <thread>
#include <vector>

namespace tt {

class VulkanContext;
struct MeshData;
} // namespace tt

struct ImDrawData;

namespace tt {

// Zeichnet eine Liste von SceneObjects: erst Schattenkarte, dann die Szene.
class Renderer {
public:
    explicit Renderer(VulkanContext& ctx);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    static constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;

    // ui: Zeichendaten der Benutzeroberfläche (Dear ImGui), wird über die Szene gelegt
    void drawFrame(const FrameParams& params, std::span<const SceneObject> objects, ImDrawData* ui = nullptr);

    // Meshes anlegen und ersetzen. Alte GPU-Daten werden erst freigegeben,
    // wenn kein Frame sie mehr benutzt. Leere Meshes werden einfach nicht gezeichnet.
    MeshHandle createMesh(const MeshData& data);
    void updateMesh(MeshHandle handle, const MeshData& data);

    // Farbtabelle für Bauteile: Farbe = Tabelle[Palette * Rollenzahl + Rolle].
    // Muss zu shaders/scene.vert passen (32 Paletten x 32 Rollen-Plätze).
    static constexpr uint32_t kPaletteTableEntries = 128 * 32; // 128 Paletten x 32 Rollen (passt zu scene.vert)
    void setPaletteTable(std::span<const glm::vec4> colors);

    // Instanzen: viele Kopien eines Meshes in einem Zeichenaufruf (Bäume, Laternen, Leute ...)
    InstanceHandle createInstances(std::span<const InstanceData> data);
    void updateInstances(InstanceHandle handle, std::span<const InstanceData> data);

    // Skelett-Modelle: Haut-Daten je Ecke (x = 4 Knochen-Indizes à 8 Bit, y = 4 Gewichte à 8 Bit).
    // Liefert den Anfang im gemeinsamen Haut-Puffer; die Instanz trägt ihn in model[0].w,
    // den Anfang ihrer Knochen in FrameParams::bones in model[1].w und markiert sich mit model[3].w = 2.
    static constexpr uint32_t kMaxBones = 32768;
    static constexpr uint32_t kMaxSkinVertices = 262144;
    uint32_t addSkinVertices(std::span<const glm::uvec2> data);

    // Vom Fenster gemeldet; Swapchain wird beim nächsten Frame neu gebaut.
    void notifyResized() { m_resized = true; }

    // Schnellstart: anfangs zeichnen Fenster nur einfaches Spiegelglas; der große Shader mit den
    // Zimmern wird im Hintergrund übersetzt. true, sobald er benutzt wird.
    bool roomsReady() const { return m_fullReady.load(std::memory_order_acquire); }

private:
    static constexpr uint32_t kFramesInFlight = 2;
    static constexpr uint32_t kShadowMapSize = 2048;
    static constexpr VkDeviceSize kPaletteTableBytes = kPaletteTableEntries * sizeof(glm::vec4);

    struct FrameData {
        VkCommandPool commandPool = VK_NULL_HANDLE;
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        VkSemaphore imageAvailable = VK_NULL_HANDLE;
        VkFence inFlight = VK_NULL_HANDLE;
        Buffer sceneUniforms;
        Buffer lights; // Punktlichter + Raster (shaders/lights.glsl)
        Buffer bones;  // Knochen-Matrizen der Skelett-Modelle (shaders/skin.glsl)
        Buffer ground; // Bodenhöhe um die Kamera (Schneewehen, shaders/scene.frag)
        VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
    };

    struct GpuMesh {
        Buffer vertices;
        Buffer indices;
        uint32_t indexCount = 0;
        uint32_t glassFirst = 0; // ab hier nur Fensterscheiben (Kit-Rolle Glas), siehe MeshPart
    };

    void createFrames();
    void createPresentSemaphores();
    void destroyPresentSemaphores();
    void createDescriptors();
    void createPipelines();
    void createShadowMap();
    void createDepthBuffer();
    void retireBuffer(Buffer& buffer);
    void releaseRetiredBuffers();
    void recreateSwapchain();

    void updateSceneUniforms(FrameData& frame, const FrameParams& params);
    void recordCommands(VkCommandBuffer cmd, uint32_t imageIndex, const FrameData& frame,
                        const FrameParams& params, std::span<const SceneObject> objects, ImDrawData* ui);
    enum class DrawPass { Solid, Particles, Ghost, Glow };
    // Der große Zimmer-Shader läuft nur für Fensterscheiben, und zwar nach allem anderen (verdeckte fallen weg)
    enum class MeshPart { All, Body, Glass };
    void drawObjects(VkCommandBuffer cmd, std::span<const SceneObject> objects, DrawPass pass, MeshPart part = MeshPart::All);

    VulkanContext& m_ctx;

    std::array<FrameData, kFramesInFlight> m_frames{};
    std::vector<VkSemaphore> m_renderFinished; // eins pro Swapchain-Image
    uint32_t m_frameIndex = 0;
    bool m_resized = false;

    Image m_depth;
    Image m_shadowMap;
    VkSampler m_shadowSampler = VK_NULL_HANDLE;

    Buffer m_paletteTable;
    Buffer m_skinVertices;
    uint32_t m_skinUsed = 0;
    VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_descriptorPool = VK_NULL_HANDLE;
    VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE;
    VkPipeline m_scenePipeline = VK_NULL_HANDLE; // schnelle Variante (Fenster ohne Zimmer)
    VkPipeline m_shadowPipeline = VK_NULL_HANDLE;
    // Volle Variante mit Zimmern hinter den Fenstern, im Hintergrund gebaut
    VkPipeline m_fullScenePipeline = VK_NULL_HANDLE;
    std::atomic<bool> m_fullReady{false};
    bool m_cacheSavedAfterFull = false;
    std::thread m_fullBuild;
    VkShaderModule m_fullVert = VK_NULL_HANDLE;
    VkShaderModule m_fullFrag = VK_NULL_HANDLE;
    // Übersetzte Shader auf der Festplatte merken: der nächste Start geht viel schneller
    VkPipelineCache m_pipelineCache = VK_NULL_HANDLE;
    void savePipelineCache();
    VkPipeline m_glowPipeline = VK_NULL_HANDLE; // Leuchtsterne (additiv)
    VkPipeline m_particlePipeline = VK_NULL_HANDLE; // Schneeflocken, Rauch (halbtransparent)
    VkPipeline m_ghostPipeline = VK_NULL_HANDLE;    // durchsichtige Vorschau (Formen-Werkzeug)
    VkPipeline m_ghostHiddenPipeline = VK_NULL_HANDLE; // dieselbe, wo sie hinter Häusern liegt (schwach)

    std::vector<GpuMesh> m_meshes;

    struct GpuInstances {
        Buffer buffer;
        uint32_t count = 0;
    };
    std::vector<GpuInstances> m_instances; // [0] = eine Einheits-Instanz für normale Objekte

    struct RetiredBuffer {
        Buffer buffer;
        uint64_t releaseFrame = 0;
    };
    std::vector<RetiredBuffer> m_retired;
    uint64_t m_frameNumber = 0; // Anzahl abgeschickter Frames
};

} // namespace tt
