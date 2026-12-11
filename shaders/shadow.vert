#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "skin.glsl"

layout(location = 0) in vec3 inPosition;

// Pro Instanz
layout(location = 3) in vec4 iModel0;
layout(location = 4) in vec4 iModel1;
layout(location = 5) in vec4 iModel2;
layout(location = 6) in vec4 iModel3;
layout(location = 7) in vec4 iColor; // a = Wind

out gl_PerVertex {
    vec4 gl_Position;
    float gl_ClipDistance[1];
};

void main() {
    // 4. Zeile kann Raumdaten von Fenstern enthalten (siehe scene.vert)
    mat4 model = obj.model * mat4(vec4(iModel0.xyz, 0.0), vec4(iModel1.xyz, 0.0), vec4(iModel2.xyz, 0.0),
                                  vec4(iModel3.xyz, 1.0));
    vec3 localPos = inPosition;
    if (iModel3.w > 1.5) { // Skelett-Modell (skin.glsl)
        localPos = (skinMatrix(uint(iModel0.w + 0.5), uint(iModel1.w + 0.5), gl_VertexIndex) * vec4(inPosition, 1.0)).xyz;
    }
    vec3 world = (model * vec4(localPos, 1.0)).xyz;
    world = applyWind(world, model[3].xyz, iColor.a);
    gl_Position = scene.lightViewProj * vec4(world, 1.0);
    gl_ClipDistance[0] = buildClip(world); // wachsendes Haus: Schatten nur vom schon gebauten Teil
}
