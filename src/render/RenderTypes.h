#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cstdint>
#include <span>

namespace tt {

// Verweis auf ein Mesh im Renderer (vom Renderer vergeben).
using MeshHandle = uint32_t;
constexpr MeshHandle kInvalidMesh = UINT32_MAX;

// Verweis auf eine Instanzliste im Renderer. kDefaultInstances = eine Einheits-Instanz.
using InstanceHandle = uint32_t;
constexpr InstanceHandle kDefaultInstances = 0;

// Eine Kopie eines Meshes: eigene Lage/Größe und Farbton. color.a = Stärke des Winds (0 = steht still).
struct InstanceData {
    glm::mat4 model{1.0f};
    glm::vec4 color{1.0f, 1.0f, 1.0f, 0.0f};
};

// Wie die Oberfläche im Stil-Shader behandelt wird.
enum class SurfaceKind : uint32_t {
    Cardboard = 0, // Gebäude: Karton mit hellen, abgegriffenen Kanten
    Ground = 1,    // Boden, Straßen, Grundstücke: weiches Papier
    Snowfall = 2,  // Partikel: fallende Schneeflocken
    Smoke = 3,     // Partikel: Rauch aus Schornsteinen
    Dust = 4,      // Partikel: Staub/Rauch der Bauanimation (Lage, Größe, Deckkraft je Instanz)
};

// Bauanimation: höchstens so viele Baustellen gleichzeitig schneiden Häuser ab (muss zu common.glsl passen)
constexpr int kMaxBuildSites = 24;

// Ein Objekt, das gezeichnet werden soll. Die Simulation erzeugt diese Liste,
// der Renderer zeichnet sie nur.
struct SceneObject {
    MeshHandle mesh = kInvalidMesh;
    InstanceHandle instances = kDefaultInstances;
    glm::mat4 model{1.0f};
    glm::vec3 size{1.0f}; // Weltgröße (für Kanten-Effekt)
    glm::vec3 color{1.0f};
    SurfaceKind surface = SurfaceKind::Ground;
    bool glow = false; // Leuchtstern (Billboard, additiv), wird nach der Szene gezeichnet
    bool particles = false; // Schneeflocken/Rauch (Billboards, halbtransparent), nach der Szene
    bool ghost = false;     // durchsichtige Vorschau (Formen-Werkzeug), nach Schnee und Rauch
};

// Punktlicht (Laterne, Scheinwerfer ...): beleuchtet alles im Umkreis `radius`.
struct PointLight {
    glm::vec3 position{0.0f};
    float radius = 10.0f;
    glm::vec3 color{1.0f};
    float intensity = 1.0f;
    // Scheinwerfer: Lichtkegel in Richtung direction; cone = cos(halber Öffnungswinkel), < -1 = Rundumlicht
    glm::vec3 direction{0.0f, -1.0f, 0.0f};
    float cone = -2.0f;
};

struct Camera {
    glm::vec3 eye{0.0f, 10.0f, 20.0f};
    glm::vec3 target{0.0f};
    float fovY = glm::radians(35.0f);
    float nearZ = 0.5f; // Nah-/Fernebene: wachsen mit der Entfernung (weites Rauszoomen)
    float farZ = 600.0f;
};

inline glm::mat4 cameraView(const Camera& camera) {
    return glm::lookAt(camera.eye, camera.target, glm::vec3(0, 1, 0));
}

inline glm::mat4 cameraProjection(const Camera& camera, float aspect) {
    glm::mat4 proj = glm::perspective(camera.fovY, aspect, camera.nearZ, camera.farZ);
    proj[1][1] *= -1.0f; // Vulkan: Y zeigt im Bild nach unten
    return proj;
}

struct FrameParams {
    Camera camera;
    glm::vec3 sunDirection{0.0f, 1.0f, 0.0f}; // zeigt zur Sonne
    glm::vec3 sunColor{1.0f};
    float shadowRadius = 30.0f; // Bereich um das Kameraziel, der Schatten bekommt
    bool shadows = true;        // Einstellungen: Schatten aus = Schattenkarte bleibt leer
    float time = 0.0f;
    bool dreamStyle = true; // Stil-Shader an/aus
    glm::vec3 ambient{1.0f};  // Faktor fürs Umgebungslicht (nachts dunkel und bläulich)
    float night = 0.0f;       // 0 = Tag, 1 = tiefe Nacht
    glm::vec3 skyColor{0.10f, 0.07f, 0.16f}; // Hintergrund (linear)
    float snowfall = 1.0f; // Stärke des fallenden Schnees (0 = kein Schneefall)
    float haze = 1.0f;     // Winterdunst in der Ferne (0 = klar)
    float viewRadius = 280.0f; // Sichtweite um das Kameraziel (Rand der Fern-Landschaft, dort Dunst)
    float hazeFocus = 0.0f;    // Bezugsentfernung für den Dunst (0 = Abstand Kamera-Ziel)
    float wind = 0.1f;         // Wetter: Wind 0..1 (Schnee schräg, Bäume, Rauch)
    float fogDensity = 0.0f;   // Wetter: Nebeldichte je Meter (0 = kein Nebel)
    float cloud = 0.0f;        // Wetter: Bewölkung 0..1
    float windDrift = 0.0f;    // Wetter: aufsummierter Windweg in Metern (Schneeflocken)
    std::span<const PointLight> lights;
    // Bauanimation: je Baustelle zwei vec4: (Mitte x/z, Achse x), (halbe Größe x/z, Baukante y, Boden y).
    // Im Grundriss wird oberhalb der Baukante nichts gezeichnet (Haus wächst von unten).
    std::span<const glm::vec4> buildSites;
    // Skelett-Animation: Knochen-Matrizen aller Figuren, je Knochen 3 vec4 (Zeilen einer 3x4-Matrix,
    // Instanz-Raum <- Bindungs-Pose). Höchstens Renderer::kMaxBones.
    std::span<const glm::vec4> bones;
    // Bodenhöhe um die Kamera (kGroundSide x kGroundSide Werte, Zeile für Zeile in z), damit Schneewehen
    // am Fuß von Wänden auch in Senken und auf Terrassen am Boden liegen. groundInfo = (Ursprung x, Ursprung z,
    // Zellgröße, Seitenlänge). Leer = keine Karte (Schneewehen dann auf absoluter Höhe 0).
    std::span<const float> ground;
    glm::vec4 groundInfo{0.0f};
    // Übersichtskarte (Zufriedenheit, Sicherheit ...): kOverlaySide x kOverlaySide Werte 0..1 (< 0 = keine Angabe),
    // Boden und Häuser werden danach rot-gelb-grün eingefärbt. overlayInfo wie groundInfo; leer = keine Karte.
    std::span<const float> overlay;
    glm::vec4 overlayInfo{0.0f};
};

constexpr uint32_t kGroundSide = 160;   // muss zu GROUND_CELLS in shaders/scene.frag passen
constexpr uint32_t kOverlaySide = 96;

} // namespace tt
