cmake_minimum_required(VERSION 3.25)
project(TinyTown LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Vulkan SDK (Loader, Header, glslc)
find_package(Vulkan REQUIRED COMPONENTS glslc)

# ---------------------------------------------------------------------------
# Externe Bibliotheken (werden beim ersten Konfigurieren von GitHub geladen).
# SYSTEM: Warnungen aus fremdem Code werden nicht angezeigt.
# ---------------------------------------------------------------------------
include(FetchContent)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG        release-3.4.22
    GIT_SHALLOW    TRUE
    SYSTEM)

# Version passend zum installierten Vulkan SDK 1.4.341
FetchContent_Declare(vk_bootstrap
    GIT_REPOSITORY https://github.com/charles-lunarg/vk-bootstrap.git
    GIT_TAG        v1.4.341
    GIT_SHALLOW    TRUE
    SYSTEM)

FetchContent_Declare(VulkanMemoryAllocator
    GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git
    GIT_TAG        v3.3.0
    GIT_SHALLOW    TRUE
    SYSTEM)

set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG        1.0.3
    GIT_SHALLOW    TRUE
    SYSTEM)

FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.9b
    GIT_SHALLOW    TRUE)

FetchContent_Declare(cgltf
    GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
    GIT_TAG        v1.15
    GIT_SHALLOW    TRUE)

FetchContent_MakeAvailable(SDL3 vk_bootstrap VulkanMemoryAllocator glm imgui cgltf)

# Dear ImGui hat keine eigene CMake-Datei: Bibliothek hier zusammenstellen
add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp)
target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC SDL3::SDL3-static Vulkan::Vulkan)

# ---------------------------------------------------------------------------
# Shader (GLSL -> SPIR-V)
# ---------------------------------------------------------------------------
set(SHADER_SOURCES
    shaders/scene.vert
    shaders/scene.frag
    shaders/shadow.vert
    shaders/glow.vert
    shaders/glow.frag
    shaders/particles.vert
    shaders/particles.frag
    shaders/ghost.frag)

set(SHADER_INCLUDES
    shaders/common.glsl
    shaders/materials.glsl
    shaders/interior.glsl
    shaders/lights.glsl
    shaders/skin.glsl)

set(SHADER_OUT_DIR ${CMAKE_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_OUT_DIR})

set(SHADER_BINARIES "")
foreach(src ${SHADER_SOURCES})
    get_filename_component(name ${src} NAME)
    set(out ${SHADER_OUT_DIR}/${name}.spv)
    add_custom_command(
        OUTPUT  ${out}
        COMMAND Vulkan::glslc --target-env=vulkan1.3 -O ${CMAKE_SOURCE_DIR}/${src} -o ${out}
        DEPENDS ${CMAKE_SOURCE_DIR}/${src} ${SHADER_INCLUDES}
        COMMENT "Kompiliere Shader ${name}")
    list(APPEND SHADER_BINARIES ${out})
endforeach()

# Schnelle Variante des Szenen-Shaders (Fenster ohne Zimmer) fÃ¼r den sofortigen Start
set(fast_out ${SHADER_OUT_DIR}/scene_fast.frag.spv)
add_custom_command(
    OUTPUT  ${fast_out}
    COMMAND Vulkan::glslc --target-env=vulkan1.3 -O -DFAST_GLASS ${CMAKE_SOURCE_DIR}/shaders/scene.frag -o ${fast_out}
    DEPENDS ${CMAKE_SOURCE_DIR}/shaders/scene.frag ${SHADER_INCLUDES}
    COMMENT "Kompiliere Shader scene_fast.frag")
list(APPEND SHADER_BINARIES ${fast_out})
add_custom_target(TinyTownShaders DEPENDS ${SHADER_BINARIES} SOURCES ${SHADER_SOURCES} ${SHADER_INCLUDES})

# ---------------------------------------------------------------------------
# Spiel
# ---------------------------------------------------------------------------
add_executable(TinyTown
    src/main.cpp
    src/app/LaunchOptions.cpp
    src/debug/Diagnostics.cpp
    src/debug/TestScenes.cpp
    src/game/CameraController.h
    src/game/CameraController.cpp
    src/game/FirstPerson.cpp
    src/game/PlayerCar.cpp
    src/game/BuildTools.h
    src/game/BuildTools.cpp
    src/game/BuildToolsTransit.cpp
    src/game/Construction.h
    src/game/Construction.cpp
    src/game/Traffic.h
    src/game/Traffic.cpp
    src/game/TrafficSteering.cpp
    src/game/VehicleCatalog.h
    src/game/VehicleCatalog.cpp
    src/game/VehicleWheels.cpp
    src/game/Emergency.cpp
    src/game/Utilities.h
    src/game/Utilities.cpp
    src/game/Transit.cpp
    src/game/Railway.cpp
    src/game/CityStats.h
    src/game/CityStats.cpp
    src/game/Budget.h
    src/game/Budget.cpp
    src/game/Districts.cpp
    src/game/Trade.cpp
    src/game/SaveGame.h
    src/game/SaveGame.cpp
    src/game/Picking.h
    src/city/RoadNetwork.h
    src/city/RoadNetwork.cpp
    src/assets/Kit.h
    src/assets/Kit.cpp
    src/assets/SkinnedModel.h
    src/assets/SkinnedModel.cpp
    src/game/People.h
    src/game/People.cpp
    src/game/PeopleScenes.cpp
    src/game/PeopleRide.cpp
    src/game/DemoCity.cpp
    src/city/HouseStyle.h
    src/city/HouseStyle.cpp
    src/city/HouseBuilder.h
    src/city/HouseBuilder.cpp
    src/city/HouseLayout.h
    src/city/GardenAddons.cpp
    src/city/HouseLayout.cpp
    src/city/HouseShape.h
    src/city/HouseShape.cpp
    src/city/Lots.h
    src/city/Lots.cpp
    src/city/Civic.cpp
    src/city/Terrain.cpp
    src/city/Bridges.cpp
    src/geometry/Polyline.h
    src/geometry/Polyline.cpp
    src/geometry/Clipping.h
    src/geometry/Clipping.cpp
    src/geometry/Polygon.h
    src/geometry/Polygon.cpp
    src/geometry/Skeleton.h
    src/geometry/Skeleton.cpp
    src/geometry/Mesh.h
    src/geometry/Mesh.cpp
    src/ui/Ui.h
    src/ui/Ui.cpp
    src/ui/Icons.h
    src/ui/Icons.cpp
    src/ui/MainMenu.h
    src/ui/MainMenu.cpp
    src/game/Settings.h
    src/game/Settings.cpp
    src/audio/Audio.h
    src/audio/Audio.cpp
    src/audio/SoundSynth.cpp
    src/audio/Soundscape.h
    src/audio/Soundscape.cpp
    src/audio/MiniaudioImpl.c
    src/render/VkCheck.h
    src/render/VmaImpl.cpp
    src/render/GpuResources.h
    src/render/GpuResources.cpp
    src/render/RenderTypes.h
    src/render/VulkanContext.h
    src/render/VulkanContext.cpp
    src/render/Renderer.h
    src/render/Renderer.cpp)

target_include_directories(TinyTown PRIVATE src)
target_include_directories(TinyTown SYSTEM PRIVATE ${cgltf_SOURCE_DIR})
# miniaudio (nur Dekoder für die Musik, public domain / MIT-0, liegt in external/)
target_include_directories(TinyTown SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/external/miniaudio)
if(MSVC)
    set_source_files_properties(src/audio/MiniaudioImpl.c PROPERTIES COMPILE_OPTIONS "/W0")
endif()
target_link_libraries(TinyTown PRIVATE
    SDL3::SDL3-static
    vk-bootstrap::vk-bootstrap
    GPUOpen::VulkanMemoryAllocator
    glm::glm
    imgui
    Vulkan::Vulkan)
target_compile_definitions(TinyTown PRIVATE
    TT_SHADER_DIR="${SHADER_OUT_DIR}"
    TT_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets"
    GLM_FORCE_DEPTH_ZERO_TO_ONE
    GLM_FORCE_RADIANS)
add_dependencies(TinyTown TinyTownShaders)

enable_testing()
add_test(NAME TinyTown.SkeletonRectangle
    COMMAND TinyTown --skeltest 0 0 10 0 10 8 0 8)
set_tests_properties(TinyTown.SkeletonRectangle PROPERTIES
    PASS_REGULAR_EXPRESSION "Skelett ok, 4 " TIMEOUT 10)

if(MSVC)
    target_compile_options(TinyTown PRIVATE /W4 /permissive- /utf-8)
    set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT TinyTown)
else()
    target_compile_options(TinyTown PRIVATE -Wall -Wextra)
endif()
