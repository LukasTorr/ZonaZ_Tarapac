// =====================================================================
//  main.cpp - Punto de entrada: ventana, audio y bucle principal.
//  Bucle clasico:  leer entrada -> actualizar (dt) -> dibujar
// =====================================================================
#include "game.h"
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <vector>
#include <cmath>

void GameSetTest(int level, int frames, float yawDeg, int mode, const char* out);
void SetSoundExport(const char* dir);

// ---------------------------------------------------------------------
//  Delta de tiempo suavizado. El tiempo medido entre cuadros fluctua
//  (+-1.5 ms) aunque el monitor refresca a ritmo fijo; usarlo directo hace
//  que la camara avance a saltitos. Se promedian los ultimos 8 cuadros y,
//  si el promedio esta cerca del periodo del monitor, se usa ese periodo.
//  Un tiron real (cuadro mucho mas largo) se respeta para no desfasar.
// ---------------------------------------------------------------------
static float SmoothDeltaTime(float raw) {
    static float hist[8] = {};
    static int n = 0, idx = 0;
    raw = raw > 1.0f / 30.0f ? 1.0f / 30.0f : raw;   // acotado: la fisica nunca da saltos enormes
    hist[idx] = raw;
    idx = (idx + 1) % 8;
    if (n < 8) n++;
    float avg = 0;
    for (int i = 0; i < n; i++) avg += hist[i];
    avg /= n;
    if (raw > avg * 1.6f) return raw;                  // tiron real
    int hz = GetMonitorRefreshRate(GetCurrentMonitor());
    if (hz > 0) {
        float period = 1.0f / hz;
        if (fabsf(avg - period) < period * 0.08f) return period;
    }
    return avg;
}

int main(int argc, char** argv) {
    bool noVsync = argc >= 5 && strcmp(argv[4], "novsync") == 0;   // solo para medir rendimiento real
    SetConfigFlags(FLAG_MSAA_4X_HINT | (noVsync ? 0 : FLAG_VSYNC_HINT) | FLAG_WINDOW_RESIZABLE);
    InitWindow(SCREEN_W, SCREEN_H, GAME_TITLE);
    SetWindowMinSize(960, 540);
    // El .exe vive en bin/ y los recursos en assets/ (raiz del proyecto): se busca la carpeta
    // assets junto al .exe y, si no esta, un nivel mas arriba. Asi el repositorio no la duplica.
    ChangeDirectory(GetApplicationDirectory());
    if (!DirectoryExists("assets") && DirectoryExists("../assets")) ChangeDirectory("..");
    SetExitKey(KEY_NULL);                           // ESC = pausa, no cerrar
    InitAudioDevice();
    // Con VSync el monitor marca el ritmo: no se fija un limite extra de FPS (chocaba con el
    // VSync y hacia irregular el tiempo entre cuadros -> tirones al moverse rapido).
    SetTargetFPS(0);
    LoadSettings();
    if (noVsync) S.vsync = false;   // medicion sin limite (no se guarda)
    ApplySettings();

    // --exportar-sonidos : guarda cada sonido generado en la carpeta "sonidos" y sale
    bool exportOnly = argc >= 2 && strcmp(argv[1], "--exportar-sonidos") == 0;
    if (exportOnly) {
        MakeDirectory("sonidos");
        SetSoundExport("sonidos");
    }

    LoadAssets();
    if (exportOnly) G.quit = true;
    else GameInit();

    // Modo prueba:  --test nivel cuadros yaw modo salida.png
    if (argc >= 7 && strcmp(argv[1], "--test") == 0)
        GameSetTest(atoi(argv[2]), atoi(argv[3]), (float)atof(argv[4]), atoi(argv[5]), argv[6]);

    // Modo medicion:  --perf segundos salida.txt  (el jugador corre solo y se registran los tiempos)
    bool perf = argc >= 4 && strcmp(argv[1], "--perf") == 0;
    float perfSecs = perf ? (float)atof(argv[2]) : 0;
    std::vector<float> fdt, fup, fdr;
    if (perf) { GameSetTest(0, -1, 0, 0, ""); G.autoRun = true; G.phaseTimer = 0.5f; }

    while (!WindowShouldClose() && !G.quit) {
        float dt = SmoothDeltaTime(GetFrameTime());

        if (!IsSoundPlaying(A.sWind)) PlaySfx1(A.sWind, 0.12f * S.ambientVolume);

        double t0 = GetTime();
        GameUpdate(dt);
        double t1 = GetTime();
        GameDraw();
        double t2 = GetTime();
        if (perf) {
            fdt.push_back(dt * 1000); fup.push_back((float)(t1 - t0) * 1000); fdr.push_back((float)(t2 - t1) * 1000);
            if (G.time > perfSecs) G.quit = true;
        }
    }
    if (perf) {
        FILE* f = fopen(argv[3], "w");
        if (f) {
            fprintf(f, "cuadro_ms;update_ms;draw_ms\n");
            for (size_t i = 0; i < fdt.size(); i++) fprintf(f, "%.3f;%.3f;%.3f\n", fdt[i], fup[i], fdr[i]);
            fclose(f);
        }
    }

    if (!exportOnly) GameShutdown();
    UnloadAssets();
    CloseAudioDevice();
    CloseWindow();
    return 0;
}
