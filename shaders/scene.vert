#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "skin.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;
layout(location = 8) in float inMaterial; // Oberflächen-Material (render/Materials.h)

// Pro Instanz (normale Objekte: eine Einheits-Instanz)
layout(location = 3) in vec4 iModel0;
layout(location = 4) in vec4 iModel1;
layout(location = 5) in vec4 iModel2;
layout(location = 6) in vec4 iModel3;
layout(location = 7) in vec4 iColor; // rgb = Farbton, a = Wind

// Farbtabelle für Bauteile aus dem Blender-Kit (64 Paletten x 32 Rollen-Plätze)
layout(set = 0, binding = 2) uniform PaletteTable {
    vec4 colors[128 * 32];
} palettes;

layout(location = 0) out vec3 vWorldPos;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec3 vLocalPos; // Position im Objekt, in Weltmaßstab
layout(location = 3) out vec3 vColor;
layout(location = 4) out float vWool; // 1 = Woll-/Filz-Oberfläche (Hecke), 0.5 = Laub/Nadeln
layout(location = 5) flat out float vMaterial;
layout(location = 6) flat out vec3 vRoomOrigin; // Ursprung des Bauteils (Fenster) in der Welt
layout(location = 7) flat out vec2 vRoomParams; // x: Raumboden unter dem Ursprung, y: halbe Glasbreite
// Gemeinsame Räume (siehe PiecePlacement::room): Grenzen links/rechts, Tiefe, Code (0 = Einzelraum)
layout(location = 8) flat out vec4 vRoomBox;
layout(location = 9) flat out vec3 vRoomTangent; // Fassadenrichtung des Fensters (Welt)
layout(location = 10) flat out vec3 vRoomOutward; // aus dem Haus heraus (Welt)
layout(location = 11) flat out float vUnlit; // Licht-Code (siehe unten): 1 = ohne Strom, 2..12 Belegung, +20 ausgewählt

void main() {
    vUnlit = 0.0;
    // Fenster tragen ihre Raumdaten in der sonst leeren 4. Zeile der Instanz-Matrix und
    // als negativen Wind-Wert (Wind <= 0 bewegt nichts); vor der Benutzung herausnehmen.
    // Skelett-Modelle (Leute) tragen dort stattdessen ihre Haut-/Knochen-Anfänge (siehe skin.glsl).
    bool skinned = iModel3.w > 1.5;
    vRoomBox = skinned ? vec4(0.0) : vec4(iModel0.w, iModel1.w, iModel2.w, iColor.a < 0.0 ? -iColor.a : 0.0);
    mat4 inst = mat4(vec4(iModel0.xyz, 0.0), vec4(iModel1.xyz, 0.0), vec4(iModel2.xyz, 0.0),
                     vec4(iModel3.xyz, 1.0));
    mat4 model = obj.model * inst;
    vec3 localPos = inPosition;
    vec3 localNormal = inNormal;
    if (skinned) {
        mat4 sm = skinMatrix(uint(iModel0.w + 0.5), uint(iModel1.w + 0.5), gl_VertexIndex);
        localPos = (sm * vec4(inPosition, 1.0)).xyz;
        localNormal = mat3(sm) * inNormal;
    }
    vRoomTangent = normalize(mat3(model)[0]);
    vRoomOutward = normalize(mat3(model)[2]);
    vec3 world = (model * vec4(localPos, 1.0)).xyz;
    world = applyWind(world, model[3].xyz, iColor.a);

    vWorldPos = world;
    vRoomOrigin = model[3].xyz;
    vNormal = transpose(inverse(mat3(model))) * localNormal;
    vLocalPos = inPosition * obj.size.xyz;
    // Bauteile: Ecke trägt die Rolle (r, mit g < 0 markiert), Instanz die Palette (r)
    if (inColor.g < -0.5) {
        int role = int(inColor.r + 0.5);
        int pal = int(iColor.r + 0.5);
        vUnlit = float(pal / 1000); // Palette + 1000 x Code: 1 ohne Strom, 2..12 Haus mit 0..10 Zehnteln bewohnt, +20 ausgewählt
        pal = pal % 1000;
        vec4 entry = palettes.colors[clamp(pal, 0, 127) * 32 + clamp(role, 0, 31)];
        vColor = entry.rgb;
        vMaterial = entry.a; // Material steht in der Farbtabelle
        vWool = inColor.b;
        vRoomParams = iColor.gb;
    } else {
        vRoomParams = vec2(0.0);
        vColor = inColor * iColor.rgb;
        vMaterial = inMaterial;
        vWool = abs(inMaterial - 13.0) < 0.5 ? 1.0 : 0.0; // Hecke: Wolle
    }
    // Fensterglas mit Raum dahinter liegt fast in der Wandebene: für den Tiefentest ein Stück zur
    // Kamera ziehen, damit die Wand nie durch die Scheibe flimmert (Rahmen steht 10 cm vor, bleibt vorne).
    vec3 depthPos = world;
    if (vRoomParams.y > 0.0 && abs(mod(vMaterial, 32.0) - 12.0) < 0.5) {
        depthPos += normalize(scene.cameraPos.xyz - world) * 0.07;
    }
    gl_Position = scene.viewProj * vec4(depthPos, 1.0);
}
