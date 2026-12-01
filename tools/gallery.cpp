// Galeria: dibuja modelos en grilla y guarda captura (herramienta de desarrollo)
#include "raylib.h"
#include <cstdio>

int main(int argc, char** argv) {
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1600, 900, "gallery");
    int n = argc - 1;
    Model* ms = new Model[n];
    for (int i = 0; i < n; i++) ms[i] = LoadModel(argv[i + 1]);
    Camera3D cam = {{0, 6, 9}, {0, 0, 0}, {0, 1, 0}, 45, CAMERA_PERSPECTIVE};
    RenderTexture2D rt = LoadRenderTexture(1600, 900);
    BeginTextureMode(rt);
    ClearBackground({90, 100, 120, 255});
    BeginMode3D(cam);
    DrawGrid(20, 1);
    int cols = 6;
    for (int i = 0; i < n; i++) {
        Vector3 p = {(i % cols - cols / 2.0f + 0.5f) * 2.2f, 0, (i / cols - 1.0f) * 2.2f};
        DrawModel(ms[i], p, 2.0f, WHITE);
        DrawLine3D(p, {p.x, p.y, p.z + 1.5f}, BLUE); // +Z azul
        DrawLine3D(p, {p.x + 1.5f, p.y, p.z}, RED);  // +X rojo
    }
    EndMode3D();
    for (int i = 0; i < n; i++) {
        Vector3 p = {(i % cols - cols / 2.0f + 0.5f) * 2.2f, -0.3f, (i / cols - 1.0f) * 2.2f + 0.8f};
        Vector2 s = GetWorldToScreen(p, cam);
        const char* nm = argv[i + 1];
        for (const char* c = nm; *c; c++) if (*c == '\\' || *c == '/') nm = c + 1;
        DrawText(nm, (int)s.x - 50, (int)s.y, 14, WHITE);
    }
    EndTextureMode();
    Image im = LoadImageFromTexture(rt.texture); ImageFlipVertical(&im); ExportImage(im, "gallery.png");
    CloseWindow();
    return 0;
}

