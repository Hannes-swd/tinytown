#include "render/Renderer.h"

#include "game/Hitch.h"
#include "geometry/Mesh.h"
#include "render/VkCheck.h"
#include "render/VulkanContext.h"

#include <glm/gtc/matrix_transform.hpp>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>

namespace tt {

namespace {

// Muss zu shaders/common.glsl passen (std140).
struct SceneUniforms {
    glm::mat4 viewProj;
    glm::mat4 lightViewProj;
    glm::vec4 sunDir;
    glm::vec4 sunColor;  // w = Zeit
    glm::vec4 cameraPos; // w = Stil
    glm::vec4 screen;    // xy = Bildgröße, z = 1/Schattenkartengröße
    glm::vec4 ambient;   // rgb = Umgebungslicht-Faktor, w = Nacht (0..1)
    glm::vec4 camRight;  // für Leuchtsterne (Billboards)
    glm::vec4 camUp;
    glm::vec4 weather;   // xyz = Kameraziel, w = Schneefall-Stärke
    glm::vec4 skyColor;  // rgb = Himmel/Dunst, w = Dunst-Stärke
    glm::vec4 view;      // x = Sichtweite um das Kameraziel, y = Dunst-Bezugsentfernung
    glm::vec4 climate;   // Wetter: x Wind, y Nebeldichte je Meter, z Bewölkung
    glm::vec4 build[kMaxBuildSites * 2]; // Bauanimation (Anzahl in screen.w), siehe FrameParams::buildSites
};

// Punktlichter auf der Grafikkarte: Liste + Raster über die Stadt. Jede Rasterzelle kennt
// die Lichter, die sie erreichen -> jeder Bildpunkt rechnet nur mit wenigen Lichtern.
// Muss zu shaders/lights.glsl passen (std430).
constexpr uint32_t kMaxLights = 1024;
constexpr uint32_t kGridSide = 32;
constexpr float kGridCell = 10.0f;
constexpr float kGridHalf = 160.0f; // Raster reicht so weit um das Kameraziel (wandert mit)
constexpr uint32_t kCellSlots = 40; // [0] = Anzahl, dann bis zu 39 Licht-Indizes
struct LightHeader {
    glm::vec4 grid;  // xy = Ursprung, z = Zellgröße, w = Zellen pro Seite
    glm::uvec4 info; // x = Anzahl Lichter
};
constexpr VkDeviceSize kLightBufferBytes = sizeof(LightHeader) + kMaxLights * 3 * sizeof(glm::vec4) +
                                           kGridSide * kGridSide * kCellSlots * sizeof(uint32_t);

// Skelett-Animation: Knochen je Bild (3 vec4 = Zeilen einer 3x4-Matrix) und Haut-Daten je Ecke
// (Knochen-Indizes 4 x 8 Bit, Gewichte 4 x 8 Bit). Muss zu shaders/skin.glsl passen.
constexpr VkDeviceSize kBoneBufferBytes = static_cast<VkDeviceSize>(Renderer::kMaxBones) * 3 * sizeof(glm::vec4);
// Bodenhöhe um die Kamera (shaders/scene.frag GroundData): vec4 Kopf + kGroundSide² Höhen,
// danach die Übersichtskarte: vec4 Kopf + kOverlaySide² Werte
constexpr VkDeviceSize kGroundBufferBytes =
    sizeof(glm::vec4) + static_cast<VkDeviceSize>(kGroundSide) * kGroundSide * sizeof(float) + sizeof(glm::vec4) +
    static_cast<VkDeviceSize>(kOverlaySide) * kOverlaySide * sizeof(float);
constexpr VkDeviceSize kSkinBufferBytes = static_cast<VkDeviceSize>(Renderer::kMaxSkinVertices) * sizeof(glm::uvec2);

struct ObjectPush {
    glm::mat4 model;
    glm::vec4 color;
    glm::vec4 size; // w = Oberflächenart
};
static_assert(sizeof(ObjectPush) <= 128, "Push-Constants müssen in 128 Byte passen");

constexpr VkShaderStageFlags kPushStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

std::vector<char> readFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        throw std::runtime_error("Datei nicht gefunden: " + path);
    }
    const std::streamsize size = file.tellg();
    std::vector<char> data(static_cast<size_t>(size));
    file.seekg(0);
    file.read(data.data(), size);
    return data;
}

const std::string kPipelineCacheFile = std::string(TT_SHADER_DIR) + "/pipeline_cache.bin";

VkShaderModule loadShader(VkDevice device, const char* name) {
    const std::vector<char> code = readFile(std::string(TT_SHADER_DIR) + "/" + name);

    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = code.size();
    info.pCode = reinterpret_cast<const uint32_t*>(code.data());

    VkShaderModule module = VK_NULL_HANDLE;
    VK_CHECK(vkCreateShaderModule(device, &info, nullptr, &module));
    return module;
}

struct PipelineDesc {
    VkShaderModule vert = VK_NULL_HANDLE;
    VkShaderModule frag = VK_NULL_HANDLE; // optional (Schattenpass hat keinen)
    VkFormat colorFormat = VK_FORMAT_UNDEFINED;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    bool depthBias = false;
    bool positionOnly = false; // Schattenpass braucht keine Normalen
    bool additive = false;     // Leuchten: Farbe addieren, Tiefe nur testen
    bool alphaBlend = false;   // Partikel: halbtransparent mischen, Tiefe nur testen
    VkCompareOp depthCompare = VK_COMPARE_OP_LESS_OR_EQUAL; // GREATER: nur verdeckte Stellen (Röntgenblick)
    const VkSpecializationInfo* fragSpec = nullptr;         // Konstanten für den Fragment-Shader
};

VkPipeline buildPipeline(VkDevice device, VkPipelineLayout layout, const PipelineDesc& desc,
                         VkPipelineCache cache = VK_NULL_HANDLE) {
    VkPipelineShaderStageCreateInfo stages[2]{};
    uint32_t stageCount = 0;
    stages[stageCount].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[stageCount].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[stageCount].module = desc.vert;
    stages[stageCount].pName = "main";
    ++stageCount;
    if (desc.frag != VK_NULL_HANDLE) {
        stages[stageCount].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[stageCount].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[stageCount].module = desc.frag;
        stages[stageCount].pName = "main";
        stages[stageCount].pSpecializationInfo = desc.fragSpec;
        ++stageCount;
    }

    // Binding 0: Mesh-Ecken; Binding 1: pro Instanz Lage (mat4) und Farbton
    VkVertexInputBindingDescription bindings[2]{};
    bindings[0] = {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    bindings[1] = {1, sizeof(InstanceData), VK_VERTEX_INPUT_RATE_INSTANCE};

    std::vector<VkVertexInputAttributeDescription> attributes;
    attributes.push_back({0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)});
    if (!desc.positionOnly) {
        attributes.push_back({1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)});
        attributes.push_back({2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, color)});
        attributes.push_back({8, 0, VK_FORMAT_R32_SFLOAT, offsetof(Vertex, material)});
    }
    for (uint32_t c = 0; c < 4; ++c) {
        attributes.push_back({3 + c, 1, VK_FORMAT_R32G32B32A32_SFLOAT,
                              static_cast<uint32_t>(offsetof(InstanceData, model) + sizeof(glm::vec4) * c)});
    }
    attributes.push_back({7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(InstanceData, color)});

    VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertexInput.vertexBindingDescriptionCount = 2;
    vertexInput.pVertexBindingDescriptions = bindings;
    vertexInput.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributes.size());
    vertexInput.pVertexAttributeDescriptions = attributes.data();

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE; // Culling kommt mit Schritt 10 (Performance)
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    if (desc.depthBias) {
        raster.depthBiasEnable = VK_TRUE;
        raster.depthBiasConstantFactor = 1.25f;
        raster.depthBiasSlopeFactor = 1.75f;
    }

    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthStencil{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = (desc.additive || desc.alphaBlend) ? VK_FALSE : VK_TRUE;
    depthStencil.depthCompareOp = desc.depthCompare;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                     VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    if (desc.additive) {
        blendAttachment.blendEnable = VK_TRUE;
        blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
        blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
    } else if (desc.alphaBlend) {
        blendAttachment.blendEnable = VK_TRUE;
        blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
        blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
    }

    const bool hasColor = desc.colorFormat != VK_FORMAT_UNDEFINED;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = hasColor ? 1u : 0u;
    blend.pAttachments = hasColor ? &blendAttachment : nullptr;

    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;

    VkPipelineRenderingCreateInfo renderingInfo{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    renderingInfo.colorAttachmentCount = hasColor ? 1u : 0u;
    renderingInfo.pColorAttachmentFormats = hasColor ? &desc.colorFormat : nullptr;
    renderingInfo.depthAttachmentFormat = desc.depthFormat;

    VkGraphicsPipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pipelineInfo.pNext = &renderingInfo;
    pipelineInfo.stageCount = stageCount;
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &raster;
    pipelineInfo.pMultisampleState = &multisample;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &blend;
    pipelineInfo.pDynamicState = &dynamic;
    pipelineInfo.layout = layout;

    VkPipeline pipeline = VK_NULL_HANDLE;
    VK_CHECK(vkCreateGraphicsPipelines(device, cache, 1, &pipelineInfo, nullptr, &pipeline));
    return pipeline;
}

void setViewportAndScissor(VkCommandBuffer cmd, VkExtent2D extent) {
    VkViewport viewport{};
    viewport.width = static_cast<float>(extent.width);
    viewport.height = static_cast<float>(extent.height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(cmd, 0, 1, &viewport);

    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetScissor(cmd, 0, 1, &scissor);
}

} // namespace

// ===========================================================================
// Aufbau / Abbau
// ===========================================================================

Renderer::Renderer(VulkanContext& ctx) : m_ctx(ctx) {
    createFrames();
    createPresentSemaphores();
    createShadowMap();
    createDepthBuffer();
    createDescriptors();
    createPipelines();

    // Instanzliste 0: eine Einheits-Instanz für alle normalen Objekte
    const InstanceData identity{};
    createInstances(std::span<const InstanceData>(&identity, 1));
}

Renderer::~Renderer() {
    VkDevice device = m_ctx.device();
    VmaAllocator allocator = m_ctx.allocator();
    if (m_fullBuild.joinable()) {
        m_fullBuild.join(); // Hintergrund-Übersetzung abwarten
    }
    vkDeviceWaitIdle(device);
    savePipelineCache();
    vkDestroyPipeline(device, m_fullScenePipeline, nullptr);
    vkDestroyShaderModule(device, m_fullFrag, nullptr);
    vkDestroyShaderModule(device, m_fullVert, nullptr);
    vkDestroyPipelineCache(device, m_pipelineCache, nullptr);

    for (GpuMesh& mesh : m_meshes) {
        destroyBuffer(allocator, mesh.vertices);
        destroyBuffer(allocator, mesh.indices);
    }
    for (GpuInstances& inst : m_instances) {
        destroyBuffer(allocator, inst.buffer);
    }
    destroyBuffer(allocator, m_paletteTable);
    for (RetiredBuffer& retired : m_retired) {
        destroyBuffer(allocator, retired.buffer);
    }

    vkDestroyPipeline(device, m_scenePipeline, nullptr);
    vkDestroyPipeline(device, m_shadowPipeline, nullptr);
    vkDestroyPipeline(device, m_glowPipeline, nullptr);
    vkDestroyPipeline(device, m_particlePipeline, nullptr);
    vkDestroyPipeline(device, m_ghostPipeline, nullptr);
    vkDestroyPipeline(device, m_ghostHiddenPipeline, nullptr);
    vkDestroyPipelineLayout(device, m_pipelineLayout, nullptr);
    vkDestroyDescriptorPool(device, m_descriptorPool, nullptr);
    vkDestroyDescriptorSetLayout(device, m_setLayout, nullptr);
    destroyBuffer(allocator, m_skinVertices);

    vkDestroySampler(device, m_shadowSampler, nullptr);
    destroyImage(allocator, device, m_shadowMap);
    destroyImage(allocator, device, m_depth);
    destroyPresentSemaphores();

    for (FrameData& frame : m_frames) {
        destroyBuffer(allocator, frame.sceneUniforms);
        destroyBuffer(allocator, frame.lights);
        destroyBuffer(allocator, frame.bones);
        destroyBuffer(allocator, frame.ground);
        vkDestroyFence(device, frame.inFlight, nullptr);
        vkDestroySemaphore(device, frame.imageAvailable, nullptr);
        vkDestroyCommandPool(device, frame.commandPool, nullptr);
    }
}

void Renderer::createFrames() {
    VkDevice device = m_ctx.device();

    for (FrameData& frame : m_frames) {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = m_ctx.graphicsQueueFamily();
        VK_CHECK(vkCreateCommandPool(device, &poolInfo, nullptr, &frame.commandPool));

        VkCommandBufferAllocateInfo allocInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocInfo.commandPool = frame.commandPool;
        allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocInfo.commandBufferCount = 1;
        VK_CHECK(vkAllocateCommandBuffers(device, &allocInfo, &frame.commandBuffer));

        VkSemaphoreCreateInfo semInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VK_CHECK(vkCreateSemaphore(device, &semInfo, nullptr, &frame.imageAvailable));

        VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        VK_CHECK(vkCreateFence(device, &fenceInfo, nullptr, &frame.inFlight));

        frame.sceneUniforms =
            createHostBuffer(m_ctx.allocator(), sizeof(SceneUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        frame.lights = createHostBuffer(m_ctx.allocator(), kLightBufferBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        std::memset(frame.lights.mapped, 0, kLightBufferBytes);
        frame.bones = createHostBuffer(m_ctx.allocator(), kBoneBufferBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        std::memset(frame.bones.mapped, 0, kBoneBufferBytes);
        frame.ground = createHostBuffer(m_ctx.allocator(), kGroundBufferBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        std::memset(frame.ground.mapped, 0, kGroundBufferBytes);
    }
}

void Renderer::createPresentSemaphores() {
    VkSemaphoreCreateInfo semInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    m_renderFinished.resize(m_ctx.swapchainImages().size());
    for (VkSemaphore& sem : m_renderFinished) {
        VK_CHECK(vkCreateSemaphore(m_ctx.device(), &semInfo, nullptr, &sem));
    }
}

void Renderer::destroyPresentSemaphores() {
    for (VkSemaphore sem : m_renderFinished) {
        vkDestroySemaphore(m_ctx.device(), sem, nullptr);
    }
    m_renderFinished.clear();
}

void Renderer::createShadowMap() {
    m_shadowMap = createDepthImage(m_ctx.allocator(), m_ctx.device(), {kShadowMapSize, kShadowMapSize},
                                   kDepthFormat,
                                   VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);

    // Vergleichs-Sampler: Hardware liefert bereits gefilterte 0..1-Werte
    VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    info.magFilter = VK_FILTER_LINEAR;
    info.minFilter = VK_FILTER_LINEAR;
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    info.compareEnable = VK_TRUE;
    info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    info.maxLod = 1.0f;
    VK_CHECK(vkCreateSampler(m_ctx.device(), &info, nullptr, &m_shadowSampler));
}

void Renderer::createDepthBuffer() {
    m_depth = createDepthImage(m_ctx.allocator(), m_ctx.device(), m_ctx.swapchainExtent(), kDepthFormat,
                               VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
}

void Renderer::createDescriptors() {
    VkDevice device = m_ctx.device();

    // Farbtabelle: eine Puffer für alle Frames (ändert sich selten)
    m_paletteTable = createHostBuffer(m_ctx.allocator(), kPaletteTableBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    std::memset(m_paletteTable.mapped, 0, kPaletteTableBytes);
    m_skinVertices = createHostBuffer(m_ctx.allocator(), kSkinBufferBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    std::memset(m_skinVertices.mapped, 0, kSkinBufferBytes);

    VkDescriptorSetLayoutBinding bindings[7]{};
    bindings[6].binding = 6; // Bodenhöhe (Schneewehen)
    bindings[6].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[6].descriptorCount = 1;
    bindings[6].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    for (uint32_t b = 4; b < 6; ++b) {
        bindings[b].binding = b; // 4 = Knochen je Bild, 5 = Haut-Daten der Ecken
        bindings[b].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        bindings[b].descriptorCount = 1;
        bindings[b].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    }
    bindings[3].binding = 3;
    bindings[3].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[3].descriptorCount = 1;
    bindings[3].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[2].binding = 2;
    bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[2].descriptorCount = 1;
    bindings[2].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layoutInfo.bindingCount = 7;
    layoutInfo.pBindings = bindings;
    VK_CHECK(vkCreateDescriptorSetLayout(device, &layoutInfo, nullptr, &m_setLayout));

    VkDescriptorPoolSize poolSizes[3]{};
    poolSizes[0] = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kFramesInFlight * 2};
    poolSizes[1] = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kFramesInFlight};
    poolSizes[2] = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, kFramesInFlight * 4};

    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = kFramesInFlight;
    poolInfo.poolSizeCount = 3;
    poolInfo.pPoolSizes = poolSizes;
    VK_CHECK(vkCreateDescriptorPool(device, &poolInfo, nullptr, &m_descriptorPool));

    for (FrameData& frame : m_frames) {
        VkDescriptorSetAllocateInfo allocInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocInfo.descriptorPool = m_descriptorPool;
        allocInfo.descriptorSetCount = 1;
        allocInfo.pSetLayouts = &m_setLayout;
        VK_CHECK(vkAllocateDescriptorSets(device, &allocInfo, &frame.descriptorSet));

        VkDescriptorBufferInfo bufferInfo{frame.sceneUniforms.buffer, 0, sizeof(SceneUniforms)};
        VkDescriptorImageInfo imageInfo{m_shadowSampler, m_shadowMap.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

        VkDescriptorBufferInfo paletteInfo{m_paletteTable.buffer, 0, kPaletteTableBytes};

        VkDescriptorBufferInfo lightInfo{frame.lights.buffer, 0, kLightBufferBytes};

        VkDescriptorBufferInfo boneInfo{frame.bones.buffer, 0, kBoneBufferBytes};
        VkDescriptorBufferInfo skinInfo{m_skinVertices.buffer, 0, kSkinBufferBytes};

        VkDescriptorBufferInfo groundInfo{frame.ground.buffer, 0, kGroundBufferBytes};
        VkWriteDescriptorSet writes[7]{};
        writes[6].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[6].dstSet = frame.descriptorSet;
        writes[6].dstBinding = 6;
        writes[6].descriptorCount = 1;
        writes[6].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[6].pBufferInfo = &groundInfo;
        for (uint32_t b = 4; b < 6; ++b) {
            writes[b].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[b].dstSet = frame.descriptorSet;
            writes[b].dstBinding = b;
            writes[b].descriptorCount = 1;
            writes[b].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[b].pBufferInfo = b == 4 ? &boneInfo : &skinInfo;
        }
        writes[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[3].dstSet = frame.descriptorSet;
        writes[3].dstBinding = 3;
        writes[3].descriptorCount = 1;
        writes[3].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[3].pBufferInfo = &lightInfo;
        writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[2].dstSet = frame.descriptorSet;
        writes[2].dstBinding = 2;
        writes[2].descriptorCount = 1;
        writes[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[2].pBufferInfo = &paletteInfo;
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = frame.descriptorSet;
        writes[0].dstBinding = 0;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[0].pBufferInfo = &bufferInfo;
        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet = frame.descriptorSet;
        writes[1].dstBinding = 1;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[1].pImageInfo = &imageInfo;
        vkUpdateDescriptorSets(device, 7, writes, 0, nullptr);
    }
}

uint32_t Renderer::addSkinVertices(std::span<const glm::uvec2> data) {
    if (m_skinUsed + data.size() > kMaxSkinVertices) {
        throw std::runtime_error("Zu viele Haut-Ecken für Skelett-Modelle");
    }
    const uint32_t base = m_skinUsed;
    std::memcpy(static_cast<glm::uvec2*>(m_skinVertices.mapped) + base, data.data(), data.size_bytes());
    m_skinUsed += static_cast<uint32_t>(data.size());
    return base;
}

void Renderer::setPaletteTable(std::span<const glm::vec4> colors) {
    const size_t bytes = std::min(colors.size_bytes(), static_cast<size_t>(kPaletteTableBytes));
    std::memcpy(m_paletteTable.mapped, colors.data(), bytes);
}

void Renderer::createPipelines() {
    VkDevice device = m_ctx.device();

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = kPushStages;
    pushRange.size = sizeof(ObjectPush);

    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &m_setLayout;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    VK_CHECK(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &m_pipelineLayout));

    // Pipeline-Cache von der Festplatte (falls vorhanden): bereits übersetzte Shader laden sofort
    {
        std::vector<char> data;
        std::ifstream in(kPipelineCacheFile, std::ios::binary | std::ios::ate);
        if (in) {
            data.resize(static_cast<size_t>(in.tellg()));
            in.seekg(0);
            in.read(data.data(), static_cast<std::streamsize>(data.size()));
        }
        VkPipelineCacheCreateInfo cacheInfo{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        cacheInfo.initialDataSize = data.size();
        cacheInfo.pInitialData = data.empty() ? nullptr : data.data();
        if (vkCreatePipelineCache(device, &cacheInfo, nullptr, &m_pipelineCache) != VK_SUCCESS) {
            cacheInfo.initialDataSize = 0; // alter/fremder Cache: leer anfangen
            cacheInfo.pInitialData = nullptr;
            VK_CHECK(vkCreatePipelineCache(device, &cacheInfo, nullptr, &m_pipelineCache));
        }
    }

    VkShaderModule sceneVert = loadShader(device, "scene.vert.spv");
    VkShaderModule fastFrag = loadShader(device, "scene_fast.frag.spv");
    VkShaderModule shadowVert = loadShader(device, "shadow.vert.spv");

    PipelineDesc sceneDesc;
    sceneDesc.vert = sceneVert;
    sceneDesc.frag = fastFrag;
    sceneDesc.colorFormat = m_ctx.swapchainFormat();
    sceneDesc.depthFormat = kDepthFormat;
    m_scenePipeline = buildPipeline(device, m_pipelineLayout, sceneDesc, m_pipelineCache);

    // Voller Shader (Zimmer hinter den Fenstern) im Hintergrund: das Spiel ist sofort spielbar
    m_fullVert = loadShader(device, "scene.vert.spv");
    m_fullFrag = loadShader(device, "scene.frag.spv");
    PipelineDesc fullDesc = sceneDesc;
    fullDesc.vert = m_fullVert;
    fullDesc.frag = m_fullFrag;
    m_fullBuild = std::thread([this, device, fullDesc] {
        try {
            m_fullScenePipeline = buildPipeline(device, m_pipelineLayout, fullDesc, m_pipelineCache);
            m_fullReady.store(true, std::memory_order_release);
        } catch (const std::exception&) {
            // dann bleibt es beim einfachen Glas
        }
    });

    PipelineDesc shadowDesc;
    shadowDesc.vert = shadowVert;
    shadowDesc.depthFormat = kDepthFormat;
    shadowDesc.depthBias = true;
    shadowDesc.positionOnly = true;
    m_shadowPipeline = buildPipeline(device, m_pipelineLayout, shadowDesc, m_pipelineCache);

    VkShaderModule glowVert = loadShader(device, "glow.vert.spv");
    VkShaderModule glowFrag = loadShader(device, "glow.frag.spv");
    PipelineDesc glowDesc;
    glowDesc.vert = glowVert;
    glowDesc.frag = glowFrag;
    glowDesc.colorFormat = m_ctx.swapchainFormat();
    glowDesc.depthFormat = kDepthFormat;
    glowDesc.additive = true;
    m_glowPipeline = buildPipeline(device, m_pipelineLayout, glowDesc, m_pipelineCache);
    vkDestroyShaderModule(device, glowFrag, nullptr);
    vkDestroyShaderModule(device, glowVert, nullptr);

    // Schneeflocken und Rauch: halbtransparente Billboards, Tiefe nur testen
    VkShaderModule partVert = loadShader(device, "particles.vert.spv");
    VkShaderModule partFrag = loadShader(device, "particles.frag.spv");
    PipelineDesc partDesc;
    partDesc.vert = partVert;
    partDesc.frag = partFrag;
    partDesc.colorFormat = m_ctx.swapchainFormat();
    partDesc.depthFormat = kDepthFormat;
    partDesc.alphaBlend = true;
    m_particlePipeline = buildPipeline(device, m_pipelineLayout, partDesc, m_pipelineCache);
    vkDestroyShaderModule(device, partFrag, nullptr);
    vkDestroyShaderModule(device, partVert, nullptr);

    // Formen-Werkzeug: durchsichtiger Kasten (Ecken wie die Szene, eigener einfacher Fragment-Shader)
    VkShaderModule ghostFrag = loadShader(device, "ghost.frag.spv");
    PipelineDesc ghostDesc = sceneDesc;
    ghostDesc.frag = ghostFrag;
    ghostDesc.alphaBlend = true;
    m_ghostPipeline = buildPipeline(device, m_pipelineLayout, ghostDesc, m_pipelineCache);
    // Dieselben Kästen, wo sie hinter Häusern liegen: schwach durchscheinend (Konstante 0 = verdeckt)
    const VkSpecializationMapEntry hiddenEntry{0, 0, sizeof(VkBool32)};
    const VkBool32 hiddenValue = VK_TRUE;
    const VkSpecializationInfo hiddenSpec{1, &hiddenEntry, sizeof(VkBool32), &hiddenValue};
    ghostDesc.depthCompare = VK_COMPARE_OP_GREATER;
    ghostDesc.fragSpec = &hiddenSpec;
    m_ghostHiddenPipeline = buildPipeline(device, m_pipelineLayout, ghostDesc, m_pipelineCache);
    vkDestroyShaderModule(device, ghostFrag, nullptr);

    vkDestroyShaderModule(device, shadowVert, nullptr);
    vkDestroyShaderModule(device, fastFrag, nullptr);
    vkDestroyShaderModule(device, sceneVert, nullptr);
}

void Renderer::savePipelineCache() {
    size_t size = 0;
    VkDevice device = m_ctx.device();
    if (vkGetPipelineCacheData(device, m_pipelineCache, &size, nullptr) != VK_SUCCESS || size == 0) {
        return;
    }
    std::vector<char> data(size);
    if (vkGetPipelineCacheData(device, m_pipelineCache, &size, data.data()) != VK_SUCCESS) {
        return;
    }
    std::ofstream out(kPipelineCacheFile, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(size));
}

constexpr int kGlassRole = 3; // Role::Glass in city/HouseStyle.h

MeshHandle Renderer::createMesh(const MeshData& data) {
    m_meshes.emplace_back();
    const auto handle = static_cast<MeshHandle>(m_meshes.size() - 1);
    updateMesh(handle, data);
    return handle;
}

void Renderer::updateMesh(MeshHandle handle, const MeshData& data) {
    VmaAllocator allocator = m_ctx.allocator();
    GpuMesh& mesh = m_meshes.at(handle);

    // Alte Daten können noch von Frames auf der GPU benutzt werden
    retireBuffer(mesh.vertices);
    retireBuffer(mesh.indices);
    mesh.indexCount = 0;

    if (data.empty()) {
        return;
    }

    const VkDeviceSize vbSize = data.vertices.size() * sizeof(Vertex);
    const VkDeviceSize ibSize = data.indices.size() * sizeof(uint32_t);

    // TODO (Schritt 10): statische Meshes in Grafikkarten-Speicher kopieren
    mesh.vertices = createHostBuffer(allocator, vbSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    mesh.indices = createHostBuffer(allocator, ibSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    std::memcpy(mesh.vertices.mapped, data.vertices.data(), vbSize);
    // Dreiecke der Fensterscheiben ans Ende sortieren (Rolle steht in color.r, markiert durch color.g < 0)
    auto* out = static_cast<uint32_t*>(mesh.indices.mapped);
    const auto isGlass = [&](size_t i) {
        const glm::vec3& c = data.vertices[data.indices[i]].color;
        return c.g < -0.5f && static_cast<int>(c.r + 0.5f) == kGlassRole;
    };
    uint32_t n = 0;
    for (const bool glass : {false, true}) {
        if (glass) {
            mesh.glassFirst = n;
        }
        for (size_t i = 0; i + 2 < data.indices.size(); i += 3) {
            if (isGlass(i) == glass) {
                out[n++] = data.indices[i];
                out[n++] = data.indices[i + 1];
                out[n++] = data.indices[i + 2];
            }
        }
    }
    mesh.indexCount = n;
}

InstanceHandle Renderer::createInstances(std::span<const InstanceData> data) {
    m_instances.emplace_back();
    const auto handle = static_cast<InstanceHandle>(m_instances.size() - 1);
    updateInstances(handle, data);
    return handle;
}

void Renderer::updateInstances(InstanceHandle handle, std::span<const InstanceData> data) {
    GpuInstances& inst = m_instances.at(handle);
    const VkDeviceSize size = data.size() * sizeof(InstanceData);
    inst.count = static_cast<uint32_t>(data.size());
    if (data.empty()) {
        retireBuffer(inst.buffer);
        return;
    }
    // Gleich groß oder kleiner: Puffer weiterverwenden geht nicht, da evtl. noch in Benutzung
    retireBuffer(inst.buffer);
    inst.buffer = createHostBuffer(m_ctx.allocator(), size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    std::memcpy(inst.buffer.mapped, data.data(), size);
}

void Renderer::retireBuffer(Buffer& buffer) {
    if (buffer.buffer != VK_NULL_HANDLE) {
        m_retired.push_back({buffer, m_frameNumber + kFramesInFlight});
    }
    buffer = {};
}

void Renderer::releaseRetiredBuffers() {
    VmaAllocator allocator = m_ctx.allocator();
    auto it = std::remove_if(m_retired.begin(), m_retired.end(), [&](RetiredBuffer& retired) {
        if (retired.releaseFrame <= m_frameNumber) {
            destroyBuffer(allocator, retired.buffer);
            return true;
        }
        return false;
    });
    m_retired.erase(it, m_retired.end());
}

void Renderer::recreateSwapchain() {
    m_ctx.recreateSwapchain();
    destroyPresentSemaphores();
    createPresentSemaphores();
    destroyImage(m_ctx.allocator(), m_ctx.device(), m_depth);
    createDepthBuffer();
    m_resized = false;
}

// ===========================================================================
// Pro Frame
// ===========================================================================

void Renderer::updateSceneUniforms(FrameData& frame, const FrameParams& params) {
    const VkExtent2D extent = m_ctx.swapchainExtent();
    const float aspect = static_cast<float>(extent.width) / static_cast<float>(extent.height);

    const glm::mat4 proj = cameraProjection(params.camera, aspect);
    const glm::mat4 view = cameraView(params.camera);

    // Sonne: orthografische Projektion über den sichtbaren Bereich
    const glm::vec3 sunDir = glm::normalize(params.sunDirection);
    const glm::vec3 center = params.camera.target;
    const float radius = params.shadowRadius;
    const float lightDistance = radius * 3.0f + 40.0f;
    const glm::mat4 lightView = glm::lookAt(center + sunDir * lightDistance, center, glm::vec3(0, 1, 0));
    const glm::mat4 lightProj = glm::ortho(-radius, radius, -radius, radius, 1.0f, lightDistance * 2.0f);

    SceneUniforms u{};
    u.viewProj = proj * view;
    u.lightViewProj = lightProj * lightView;
    u.sunDir = glm::vec4(sunDir, 0.0f);
    u.sunColor = glm::vec4(params.sunColor, params.time);
    u.cameraPos = glm::vec4(params.camera.eye, params.dreamStyle ? 1.0f : 0.0f);
    u.screen = glm::vec4(static_cast<float>(extent.width), static_cast<float>(extent.height),
                         1.0f / static_cast<float>(kShadowMapSize), 0.0f);
    u.ambient = glm::vec4(params.ambient, params.night);
    u.camRight = glm::vec4(view[0][0], view[1][0], view[2][0], 0.0f);
    u.camUp = glm::vec4(view[0][1], view[1][1], view[2][1], 0.0f);
    u.weather = glm::vec4(params.camera.target, params.snowfall);
    u.skyColor = glm::vec4(params.skyColor, params.haze);
    u.view = glm::vec4(params.viewRadius,
                       params.hazeFocus > 0.0f ? params.hazeFocus : glm::length(params.camera.target - params.camera.eye),
                       params.shadowRadius, 0.0f);
    u.climate = glm::vec4(params.wind, params.fogDensity, params.cloud, params.windDrift);
    const size_t sites = std::min(params.buildSites.size() / 2, static_cast<size_t>(kMaxBuildSites));
    for (size_t i = 0; i < sites * 2; ++i) {
        u.build[i] = params.buildSites[i];
    }
    u.screen.w = static_cast<float>(sites);
    std::memcpy(frame.sceneUniforms.mapped, &u, sizeof(u));

    // Bodenhöhe: Kopf (Ursprung x/z, Zellgröße, Seitenlänge; Seitenlänge 0 = keine Karte) + Höhen
    {
        auto* g = static_cast<uint8_t*>(frame.ground.mapped);
        const size_t n = static_cast<size_t>(kGroundSide) * kGroundSide;
        const bool has = params.ground.size() == n;
        const glm::vec4 info = has ? params.groundInfo : glm::vec4(0.0f);
        std::memcpy(g, &info, sizeof(glm::vec4));
        if (has) {
            std::memcpy(g + sizeof(glm::vec4), params.ground.data(), n * sizeof(float));
        }
        // Übersichtskarte direkt hinter den Höhen
        uint8_t* o = g + sizeof(glm::vec4) + n * sizeof(float);
        const size_t m = static_cast<size_t>(kOverlaySide) * kOverlaySide;
        const bool map = params.overlay.size() == m;
        const glm::vec4 oinfo = map ? params.overlayInfo : glm::vec4(0.0f);
        std::memcpy(o, &oinfo, sizeof(glm::vec4));
        if (map) {
            std::memcpy(o + sizeof(glm::vec4), params.overlay.data(), m * sizeof(float));
        }
    }
    // Punktlichter in die Rasterzellen eintragen, die sie erreichen
    if (!params.bones.empty()) {
        const size_t boneBytes = std::min(params.bones.size_bytes(), static_cast<size_t>(kBoneBufferBytes));
        std::memcpy(frame.bones.mapped, params.bones.data(), boneBytes);
    }

    auto* bytes = static_cast<uint8_t*>(frame.lights.mapped);
    auto* header = reinterpret_cast<LightHeader*>(bytes);
    auto* lights = reinterpret_cast<glm::vec4*>(bytes + sizeof(LightHeader));
    auto* cells = reinterpret_cast<uint32_t*>(bytes + sizeof(LightHeader) + kMaxLights * 3 * sizeof(glm::vec4));
    std::memset(cells, 0, kGridSide * kGridSide * kCellSlots * sizeof(uint32_t));
    const uint32_t count = std::min(static_cast<uint32_t>(params.lights.size()), kMaxLights);
    // Raster folgt dem Kameraziel (auf Zellen gerastert), damit Lichter überall in der endlosen Welt wirken
    const float gox = std::floor(params.camera.target.x / kGridCell) * kGridCell - kGridHalf;
    const float goz = std::floor(params.camera.target.z / kGridCell) * kGridCell - kGridHalf;
    header->grid = glm::vec4(gox, goz, kGridCell, static_cast<float>(kGridSide));
    header->info = glm::uvec4(count, kCellSlots, 0, 0);
    for (uint32_t i = 0; i < count; ++i) {
        const PointLight& l = params.lights[i];
        lights[i * 3] = glm::vec4(l.position, l.radius);
        lights[i * 3 + 1] = glm::vec4(l.color, l.intensity);
        lights[i * 3 + 2] = glm::vec4(l.direction, l.cone);
        const int x0 = static_cast<int>(std::floor((l.position.x - l.radius - gox) / kGridCell));
        const int x1 = static_cast<int>(std::floor((l.position.x + l.radius - gox) / kGridCell));
        const int z0 = static_cast<int>(std::floor((l.position.z - l.radius - goz) / kGridCell));
        const int z1 = static_cast<int>(std::floor((l.position.z + l.radius - goz) / kGridCell));
        for (int z = std::max(z0, 0); z <= std::min(z1, static_cast<int>(kGridSide) - 1); ++z) {
            for (int x = std::max(x0, 0); x <= std::min(x1, static_cast<int>(kGridSide) - 1); ++x) {
                uint32_t* cell = cells + (static_cast<uint32_t>(z) * kGridSide + static_cast<uint32_t>(x)) * kCellSlots;
                if (cell[0] < kCellSlots - 1) {
                    cell[1 + cell[0]] = i;
                    ++cell[0];
                }
            }
        }
    }
}

void Renderer::drawFrame(const FrameParams& params, std::span<const SceneObject> objects, ImDrawData* ui) {
    VkDevice device = m_ctx.device();
    FrameData& frame = m_frames[m_frameIndex];
    if (!m_cacheSavedAfterFull && roomsReady()) {
        m_cacheSavedAfterFull = true;
        savePipelineCache(); // gleich sichern, falls das Spiel später hart beendet wird
    }

    {
        hitch::Wait hw;
        VK_CHECK(vkWaitForFences(device, 1, &frame.inFlight, VK_TRUE, UINT64_MAX));
    }
    releaseRetiredBuffers();

    uint32_t imageIndex = 0;
    VkResult acquire = VK_SUCCESS;
    {
        hitch::Wait hw;
        acquire = vkAcquireNextImageKHR(device, m_ctx.swapchain(), UINT64_MAX, frame.imageAvailable, VK_NULL_HANDLE,
                                        &imageIndex);
    }
    if (acquire == VK_ERROR_OUT_OF_DATE_KHR) {
        recreateSwapchain();
        return;
    }
    if (acquire != VK_SUCCESS && acquire != VK_SUBOPTIMAL_KHR) {
        VK_CHECK(acquire);
    }

    VK_CHECK(vkResetFences(device, 1, &frame.inFlight));
    updateSceneUniforms(frame, params);

    VK_CHECK(vkResetCommandBuffer(frame.commandBuffer, 0));
    recordCommands(frame.commandBuffer, imageIndex, frame, params, objects, ui);

    VkSemaphoreSubmitInfo waitInfo{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    waitInfo.semaphore = frame.imageAvailable;
    waitInfo.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

    VkSemaphoreSubmitInfo signalInfo{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    signalInfo.semaphore = m_renderFinished[imageIndex];
    signalInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;

    VkCommandBufferSubmitInfo cmdInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cmdInfo.commandBuffer = frame.commandBuffer;

    VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    submit.waitSemaphoreInfoCount = 1;
    submit.pWaitSemaphoreInfos = &waitInfo;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &cmdInfo;
    submit.signalSemaphoreInfoCount = 1;
    submit.pSignalSemaphoreInfos = &signalInfo;
    VK_CHECK(vkQueueSubmit2(m_ctx.graphicsQueue(), 1, &submit, frame.inFlight));
    ++m_frameNumber;

    VkSwapchainKHR swapchain = m_ctx.swapchain();
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &m_renderFinished[imageIndex];
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain;
    present.pImageIndices = &imageIndex;

    VkResult presentResult = VK_SUCCESS;
    {
        hitch::Wait hw;
        presentResult = vkQueuePresentKHR(m_ctx.graphicsQueue(), &present);
    }
    if (presentResult == VK_ERROR_OUT_OF_DATE_KHR || presentResult == VK_SUBOPTIMAL_KHR || m_resized) {
        recreateSwapchain();
    } else {
        VK_CHECK(presentResult);
    }

    m_frameIndex = (m_frameIndex + 1) % kFramesInFlight;
}

void Renderer::drawObjects(VkCommandBuffer cmd, std::span<const SceneObject> objects, DrawPass pass, MeshPart part) {
    MeshHandle bound = kInvalidMesh;
    for (const SceneObject& object : objects) {
        const DrawPass objectPass = object.glow        ? DrawPass::Glow
                                    : object.particles ? DrawPass::Particles
                                    : object.ghost     ? DrawPass::Ghost
                                                       : DrawPass::Solid;
        if (objectPass != pass) {
            continue;
        }
        if (object.mesh >= m_meshes.size() || m_meshes[object.mesh].indexCount == 0) {
            continue;
        }
        const InstanceHandle instHandle = object.instances < m_instances.size() ? object.instances : kDefaultInstances;
        const GpuInstances& inst = m_instances[instHandle];
        if (inst.count == 0) {
            continue;
        }
        const GpuMesh& mesh = m_meshes[object.mesh];
        const uint32_t first = part == MeshPart::Glass ? mesh.glassFirst : 0;
        const uint32_t end = part == MeshPart::Body ? mesh.glassFirst : mesh.indexCount;
        if (first >= end) {
            continue;
        }
        if (object.mesh != bound) {
            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &mesh.vertices.buffer, &offset);
            vkCmdBindIndexBuffer(cmd, mesh.indices.buffer, 0, VK_INDEX_TYPE_UINT32);
            bound = object.mesh;
        }
        VkDeviceSize instOffset = 0;
        vkCmdBindVertexBuffers(cmd, 1, 1, &inst.buffer.buffer, &instOffset);

        ObjectPush push{};
        push.model = object.model;
        push.color = glm::vec4(object.color, 1.0f);
        push.size = glm::vec4(object.size, static_cast<float>(object.surface));
        vkCmdPushConstants(cmd, m_pipelineLayout, kPushStages, 0, sizeof(push), &push);
        vkCmdDrawIndexed(cmd, end - first, inst.count, first, 0, 0);
    }
}

void Renderer::recordCommands(VkCommandBuffer cmd, uint32_t imageIndex, const FrameData& frame,
                              const FrameParams& params, std::span<const SceneObject> objects, ImDrawData* ui) {
    VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(cmd, &beginInfo));

    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 0, 1, &frame.descriptorSet, 0,
                            nullptr);

    constexpr VkPipelineStageFlags2 kDepthStages =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    constexpr VkAccessFlags2 kDepthAccess =
        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    // ---- 1. Schattenkarte aus Sicht der Sonne -----------------------------
    transitionImage(cmd, m_shadowMap.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, kDepthStages, kDepthAccess);

    VkRenderingAttachmentInfo shadowAttachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    shadowAttachment.imageView = m_shadowMap.view;
    shadowAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    shadowAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    shadowAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    shadowAttachment.clearValue.depthStencil = {1.0f, 0};

    VkRenderingInfo shadowPass{VK_STRUCTURE_TYPE_RENDERING_INFO};
    shadowPass.renderArea = {{0, 0}, m_shadowMap.extent};
    shadowPass.layerCount = 1;
    shadowPass.pDepthAttachment = &shadowAttachment;

    vkCmdBeginRendering(cmd, &shadowPass);
    setViewportAndScissor(cmd, m_shadowMap.extent);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_shadowPipeline);
    if (params.shadows) {
        drawObjects(cmd, objects, DrawPass::Solid);
    }
    vkCmdEndRendering(cmd);

    transitionImage(cmd, m_shadowMap.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

    // ---- 2. Szene ----------------------------------------------------------
    VkImage swapImage = m_ctx.swapchainImages()[imageIndex];
    const VkExtent2D extent = m_ctx.swapchainExtent();

    transitionImage(cmd, swapImage, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    transitionImage(cmd, m_depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, kDepthStages,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, kDepthStages, kDepthAccess);

    // Hintergrund: Himmelsfarbe der Tageszeit (lineare Werte)
    const VkClearColorValue sky{{params.skyColor.r, params.skyColor.g, params.skyColor.b, 1.0f}};

    VkRenderingAttachmentInfo colorAttachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    colorAttachment.imageView = m_ctx.swapchainImageViews()[imageIndex];
    colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.clearValue.color = sky;

    VkRenderingAttachmentInfo depthAttachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depthAttachment.imageView = m_depth.view;
    depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.clearValue.depthStencil = {1.0f, 0};

    VkRenderingInfo scenePass{VK_STRUCTURE_TYPE_RENDERING_INFO};
    scenePass.renderArea = {{0, 0}, extent};
    scenePass.layerCount = 1;
    scenePass.colorAttachmentCount = 1;
    scenePass.pColorAttachments = &colorAttachment;
    scenePass.pDepthAttachment = &depthAttachment;

    vkCmdBeginRendering(cmd, &scenePass);
    setViewportAndScissor(cmd, extent);
    // Sobald der volle Shader (Zimmer) fertig übersetzt ist, zeichnet er die Fensterscheiben
    const bool rooms = roomsReady();
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_scenePipeline);
    drawObjects(cmd, objects, DrawPass::Solid, rooms ? MeshPart::Body : MeshPart::All);
    if (rooms) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_fullScenePipeline);
        drawObjects(cmd, objects, DrawPass::Solid, MeshPart::Glass);
    }
    // Rauch und Schneeflocken: nach allem Festen, halbtransparent
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_particlePipeline);
    drawObjects(cmd, objects, DrawPass::Particles);
    // Durchsichtige Vorschau-Kästen (Formen-Werkzeug): erst die verdeckten Teile schwach, dann die sichtbaren
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_ghostHiddenPipeline);
    drawObjects(cmd, objects, DrawPass::Ghost);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_ghostPipeline);
    drawObjects(cmd, objects, DrawPass::Ghost);
    // Leuchtsterne der Lampen: zuletzt, Farbe wird addiert
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_glowPipeline);
    drawObjects(cmd, objects, DrawPass::Glow);
    if (ui != nullptr) {
        ImGui_ImplVulkan_RenderDrawData(ui, cmd); // Menü über der Szene
    }
    vkCmdEndRendering(cmd);

    transitionImage(cmd, swapImage, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_NONE, 0);

    VK_CHECK(vkEndCommandBuffer(cmd));
}

} // namespace tt
