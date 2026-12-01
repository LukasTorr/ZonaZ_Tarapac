// Herramienta de inspeccion: imprime tamano y animaciones de cada modelo
#include "raylib.h"
#include <cstdio>

int main(int argc, char** argv) {
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(100, 100, "probe");
    for (int i = 1; i < argc; i++) {
        Model m = LoadModel(argv[i]);
        BoundingBox b = GetModelBoundingBox(m);
        printf("%s\n  size %.2f x %.2f x %.2f  min(%.2f %.2f %.2f) meshes %d mats %d bones %d\n", argv[i],
               b.max.x - b.min.x, b.max.y - b.min.y, b.max.z - b.min.z, b.min.x, b.min.y, b.min.z,
               m.meshCount, m.materialCount, m.boneCount);
        for (int k = 0; k < m.meshCount; k++) {
            BoundingBox mb = GetMeshBoundingBox(m.meshes[k]);
            printf("   mesh %d mat %d  min(%.2f %.2f %.2f) max(%.2f %.2f %.2f) verts %d\n", k, m.meshMaterial[k],
                   mb.min.x, mb.min.y, mb.min.z, mb.max.x, mb.max.y, mb.max.z, m.meshes[k].vertexCount);
        }
        for (int k = 0; k < m.materialCount; k++)
            printf("   mat %d tex %d (%dx%d)\n", k, m.materials[k].maps[0].texture.id, m.materials[k].maps[0].texture.width, m.materials[k].maps[0].texture.height);
        int n = 0;
        ModelAnimation* a = LoadModelAnimations(argv[i], &n);
        for (int k = 0; k < n; k++) printf("  anim %d: %s (%d frames)\n", k, a[k].name, a[k].frameCount);
        if (n) UnloadModelAnimations(a, n);
        UnloadModel(m);
    }
    CloseWindow();
    return 0;
}
