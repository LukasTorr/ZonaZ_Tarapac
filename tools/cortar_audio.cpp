// Herramienta: recorta un audio largo en sonidos cortos detectando silencios.
// Uso: cortar_audio entrada.mp3 carpeta_salida prefijo
#include "raylib.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc < 4) { printf("uso: cortar_audio entrada carpeta prefijo [min_ventanas=25] [silencio_ventanas=12]\n"); return 1; }
    int minWin = argc > 4 ? atoi(argv[4]) : 25, gapWin = argc > 5 ? atoi(argv[5]) : 12;   // ventanas de 20 ms
    SetTraceLogLevel(LOG_WARNING);
    Wave w = LoadWave(argv[1]);
    if (w.frameCount == 0) { printf("no se pudo cargar\n"); return 1; }
    printf("original: %u frames, %u Hz, %u bits, %u canales, %.2f s\n", w.frameCount, w.sampleRate, w.sampleSize, w.channels, (float)w.frameCount / w.sampleRate);
    WaveFormat(&w, 22050, 32, 1);   // mono, float
    float* s = (float*)w.data;
    int n = (int)w.frameCount, sr = 22050, win = sr / 50;   // ventanas de 20 ms
    std::vector<float> rms;
    float mx = 0;
    for (int i = 0; i + win <= n; i += win) {
        double acc = 0;
        for (int k = 0; k < win; k++) acc += s[i + k] * s[i + k];
        rms.push_back((float)sqrt(acc / win));
        mx = fmaxf(mx, rms.back());
    }
    // envolvente resumida (cada 0.5 s)
    printf("envolvente (0.5 s por caracter, 0-9):\n");
    for (size_t i = 0; i < rms.size(); i += 25) {
        float m = 0;
        for (size_t k = i; k < i + 25 && k < rms.size(); k++) m = fmaxf(m, rms[k]);
        printf("%d", (int)(9.99f * m / mx));
    }
    printf("\n");
    float th = 0.12f * mx;
    std::vector<std::pair<int, int>> seg;   // en ventanas
    int st = -1, quiet = 0;
    for (int i = 0; i < (int)rms.size(); i++) {
        if (rms[i] > th) { if (st < 0) st = i; quiet = 0; }
        else if (st >= 0 && ++quiet > gapWin) { seg.push_back({st, i - quiet}); st = -1; quiet = 0; }   // 240 ms de silencio
    }
    if (st >= 0) seg.push_back({st, (int)rms.size() - 1});
    // partir segmentos largos en trozos de ~2.2 s, descartar los muy cortos
    std::vector<std::pair<int, int>> out;
    for (auto p : seg) {
        int len = p.second - p.first + 1;
        if (len < minWin) continue;
        while (len > 150) { out.push_back({p.first, p.first + 109}); p.first += 110; len = p.second - p.first + 1; }
        if (len >= minWin) out.push_back(p);
    }
    int idx = 0;
    for (auto p : out) {
        int a = (p.first - 3) * win, b = (p.second + 5) * win;
        if (a < 0) a = 0;
        if (b > n) b = n;
        int len = b - a;
        std::vector<short> pcm(len);
        float pk = 1e-6f;
        for (int k = 0; k < len; k++) pk = fmaxf(pk, fabsf(s[a + k]));
        int fade = sr / 50;
        for (int k = 0; k < len; k++) {
            float v = s[a + k] / pk * 0.9f;
            if (k < fade) v *= (float)k / fade;
            if (k > len - fade) v *= (float)(len - k) / fade;
            pcm[k] = (short)(v * 32000);
        }
        Wave o = {(unsigned int)len, (unsigned int)sr, 16, 1, pcm.data()};
        const char* path = TextFormat("%s/%s_%02d.wav", argv[2], argv[3], idx);
        ExportWave(o, path);
        printf("%s  %.2f s .. %.2f s  (%.2f s)\n", path, (float)a / sr, (float)b / sr, (float)len / sr);
        idx++;
    }
    UnloadWave(w);
    return 0;
}
