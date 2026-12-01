// =====================================================================
//  settings.cpp - Configuracion (volumen, sensibilidad, FOV...) guardada
//  en "settings.cfg" junto al ejecutable, en formato clave=valor.
// =====================================================================
#include "game.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>

Settings S;
static const char* CFG = "settings.cfg";

void LoadSettings() {
    FILE* f = fopen(CFG, "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof(line), f)) {
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        float v = (float)atof(eq + 1);
        if (!strcmp(line, "volumen")) S.masterVolume = Clamp(v, 0, 1);
        else if (!strcmp(line, "ambiente")) S.ambientVolume = Clamp(v, 0, 1);
        else if (!strcmp(line, "sensibilidad")) S.sensitivity = Clamp(v, 0.1f, 4.0f);
        else if (!strcmp(line, "fov")) S.fov = Clamp(v, 60, 110);
        else if (!strcmp(line, "invertirY")) S.invertY = v != 0;
        else if (!strcmp(line, "mostrarFps")) S.showFps = v != 0;
        else if (!strcmp(line, "pantallaCompleta")) S.fullscreen = v != 0;
        else if (!strcmp(line, "invertirAudio")) S.swapStereo = v != 0;
        else if (!strcmp(line, "limitarFps")) S.vsync = v != 0;
    }
    fclose(f);
}

void SaveSettings() {
    FILE* f = fopen(CFG, "w");
    if (!f) return;
    fprintf(f, "volumen=%.2f\nambiente=%.2f\nsensibilidad=%.2f\nfov=%.0f\ninvertirY=%d\nmostrarFps=%d\npantallaCompleta=%d\ninvertirAudio=%d\nlimitarFps=%d\n",
            S.masterVolume, S.ambientVolume, S.sensitivity, S.fov, S.invertY ? 1 : 0, S.showFps ? 1 : 0, S.fullscreen ? 1 : 0, S.swapStereo ? 1 : 0, S.vsync ? 1 : 0);
    fclose(f);
}

void ApplySettings() {
    SetMasterVolume(S.masterVolume);
    if (IsSoundValid(A.sWind)) SetSoundVolume(A.sWind, 0.12f * S.ambientVolume);
    bool isFull = IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE);
    if (isFull != S.fullscreen) ToggleBorderlessWindowed();
    // VSync: se activa/desactiva en caliente (sin reiniciar)
    if (S.vsync && !IsWindowState(FLAG_VSYNC_HINT)) SetWindowState(FLAG_VSYNC_HINT);
    if (!S.vsync && IsWindowState(FLAG_VSYNC_HINT)) ClearWindowState(FLAG_VSYNC_HINT);
}
