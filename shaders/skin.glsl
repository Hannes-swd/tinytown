// Skelett-Animation (Leute). Muss zu Renderer.cpp passen.
// Eine Instanz ist ein Skelett-Modell, wenn model[3].w = 2 ist. Dann stehen in model[0].w der
// Anfang ihrer Haut-Daten (je Ecke) und in model[1].w der Anfang ihrer Knochen.

layout(std430, set = 0, binding = 4) readonly buffer BoneData {
    vec4 rows[]; // je Knochen 3 Zeilen einer 3x4-Matrix
} bones;

layout(std430, set = 0, binding = 5) readonly buffer SkinData {
    uvec2 verts[]; // x: 4 Knochen-Indizes (8 Bit), y: 4 Gewichte (8 Bit)
} skin;

// Liefert die gewichtete Knochen-Matrix der Ecke (als mat4, Spalten-Form)
mat4 skinMatrix(uint skinBase, uint boneBase, int vertexIndex) {
    uvec2 sv = skin.verts[skinBase + uint(vertexIndex)];
    vec4 w = unpackUnorm4x8(sv.y);
    w /= max(w.x + w.y + w.z + w.w, 1e-4);
    vec4 r0 = vec4(0.0), r1 = vec4(0.0), r2 = vec4(0.0);
    for (int i = 0; i < 4; ++i) {
        if (w[i] <= 0.0) {
            continue;
        }
        uint b = (boneBase + ((sv.x >> (8u * uint(i))) & 0xFFu)) * 3u;
        r0 += w[i] * bones.rows[b];
        r1 += w[i] * bones.rows[b + 1u];
        r2 += w[i] * bones.rows[b + 2u];
    }
    // Zeilen -> Spalten
    return mat4(vec4(r0.x, r1.x, r2.x, 0.0), vec4(r0.y, r1.y, r2.y, 0.0), vec4(r0.z, r1.z, r2.z, 0.0),
                vec4(r0.w, r1.w, r2.w, 1.0));
}
