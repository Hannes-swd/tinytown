// Gemeinsame Daten für alle Szene-Shader. Muss zu Renderer.cpp passen.

layout(set = 0, binding = 0) uniform SceneData {
    mat4 viewProj;
    mat4 lightViewProj;
    vec4 sunDir;      // xyz: Richtung zur Sonne
    vec4 sunColor;    // rgb: Farbe/Stärke, w: Zeit in Sekunden
    vec4 cameraPos;   // xyz: Kamera, w: 1 = verträumter Stil, 0 = realistisch
    vec4 screen;      // xy: Bildgröße in Pixeln, zw: 1/Schattenkartengröße
    vec4 ambient;     // rgb: Faktor fürs Umgebungslicht, w: Nacht (0 = Tag, 1 = tiefe Nacht)
    vec4 camRight;    // Kameraachsen für Leuchtsterne
    vec4 camUp;
    vec4 weather;     // xyz: Kameraziel (Mitte des Schneefalls), w: Schneefall-Stärke 0..1
    vec4 skyColor;    // rgb: Himmel/Dunst (linear), w: Dunst-Stärke
} scene;

// Leichtes Wiegen im Wind: je höher über dem Fuß des Objekts, desto stärker.
// worldPos: Position nach Instanz-Transformation, base: Fußpunkt der Instanz, wind: Stärke
vec3 applyWind(vec3 worldPos, vec3 base, float wind) {
    if (wind <= 0.0) {
        return worldPos;
    }
    float t = scene.sunColor.w;
    float h = max(worldPos.y - base.y, 0.0);
    vec2 phase = base.xz * vec2(0.37, 0.29);
    vec2 sway = vec2(sin(t * 1.3 + phase.x) + 0.4 * sin(t * 2.9 + phase.y),
                     cos(t * 1.1 + phase.y) + 0.4 * cos(t * 3.3 + phase.x));
    worldPos.xz += sway * wind * h * h * 0.006;
    return worldPos;
}

layout(push_constant) uniform ObjectData {
    mat4 model;
    vec4 color;       // rgb: Grundfarbe
    vec4 size;        // xyz: Weltgröße, w: Oberflächenart (0 Karton, 1 Boden)
} obj;
