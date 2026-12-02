// =====================================================================
//  assets.cpp - Carga de recursos: shader de iluminacion, modelos 3D,
//  texturas procedurales, fuentes y sonidos sintetizados por codigo.
// =====================================================================
#include "game.h"
#include <map>
#include <cmath>
#include <cstring>

Assets A;
static std::map<std::string, Model*> gModels;
static std::map<std::string, CharModel*> gChars;

// ---------------------------------------------------------------------
//  Shader de iluminacion: luz direccional (sol/luna) + luz ambiente +
//  hasta 8 luces puntuales + linterna (cono con producto punto) + niebla
//  exponencial. Todo el calculo usa algebra de vectores (normales, dot).
// ---------------------------------------------------------------------
static const char* LIT_VS = R"(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
out vec3 fragPosition;
out vec2 fragTexCoord;
out vec4 fragColor;
out vec3 fragNormal;
void main() {
    fragPosition = vec3(matModel * vec4(vertexPosition, 1.0));
    fragTexCoord = vertexTexCoord;
    fragColor = vertexColor;
    fragNormal = normalize(vec3(matNormal * vec4(vertexNormal, 0.0)));
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)";

static const char* LIT_FS = R"(#version 330
in vec3 fragPosition;
in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragNormal;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 viewPos;
uniform vec3 sunDir;
uniform vec3 sunColor;
uniform vec3 ambient;
uniform vec3 fogColor;
uniform float fogDensity;
uniform int flashOn;
uniform vec3 flashPos;
uniform vec3 flashDir;
uniform int lightCount;
uniform vec3 lightPos[8];
uniform vec3 lightColor[8];
uniform float lightRadius[8];
uniform float emissive;
out vec4 finalColor;
void main() {
    vec4 tex = texture(texture0, fragTexCoord) * colDiffuse * fragColor;
    if (tex.a < 0.04) discard;
    vec3 n = normalize(fragNormal);
    // luz ambiente hemisferica (cielo arriba, suelo abajo)
    vec3 light = ambient * (0.75 + 0.25 * n.y);
    // luz direccional: Lambert  I = max(N . L, 0)
    float ndl = max(dot(n, -sunDir), 0.0);
    light += sunColor * ndl;
    // luces puntuales con atenuacion cuadratica suave
    for (int i = 0; i < 8; i++) {
        if (i >= lightCount) break;
        vec3 d = lightPos[i] - fragPosition;
        float dist = length(d);
        float att = clamp(1.0 - dist / lightRadius[i], 0.0, 1.0);
        att *= att;
        float lam = max(dot(n, d / max(dist, 0.001)), 0.0) * 0.8 + 0.2;
        light += lightColor[i] * att * lam;
    }
    // linterna: cono definido por el coseno del angulo (producto punto)
    if (flashOn == 1) {
        vec3 d = fragPosition - flashPos;
        float dist = length(d);
        vec3 dir = d / max(dist, 0.001);
        float cosA = dot(dir, flashDir);
        float spot = smoothstep(0.86, 0.97, cosA);
        float att = clamp(1.0 - dist / 30.0, 0.0, 1.0);
        float lam = max(dot(n, -dir), 0.0) * 0.7 + 0.3;
        light += vec3(1.0, 0.93, 0.78) * 2.0 * spot * att * lam;
        light += vec3(1.0, 0.93, 0.78) * 0.25 * clamp(1.0 - dist / 6.0, 0.0, 1.0);
    }
    vec3 col = tex.rgb * light + tex.rgb * emissive;
    // niebla exponencial al cuadrado
    float dist = length(viewPos - fragPosition);
    float fog = 1.0 - exp(-pow(dist * fogDensity, 2.0));
    col = mix(col, fogColor, clamp(fog, 0.0, 1.0));
    finalColor = vec4(col, tex.a);
}
)";

// ---------------------------------------------------------------------
//  Generador de numeros pseudoaleatorios rapido (para audio/texturas)
// ---------------------------------------------------------------------
static unsigned int gSeed = 1234567u;
static inline float Rnd() {  // [-1, 1]
    gSeed ^= gSeed << 13; gSeed ^= gSeed >> 17; gSeed ^= gSeed << 5;
    return (gSeed & 0xFFFFFF) / (float)0x7FFFFF - 1.0f;
}

// =====================================================================
//  Sintesis de sonido
// =====================================================================
constexpr int SR = 22050;
static const char* gExportDir = nullptr;   // si no es nulo, cada sonido se guarda como .wav
static const char* gLabel = "sonido";
static int gExportIndex = 0;
void SetSoundExport(const char* dir) { gExportDir = dir; }

// Filtro pasa-banda (biquad, RBJ) para formantes de la voz
struct BandPass {
    float b0, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    BandPass(float f, float q) {
        float w0 = 2 * PI * f / SR, al = sinf(w0) / (2 * q), a0 = 1 + al;
        b0 = al / a0; b2 = -al / a0; a1 = -2 * cosf(w0) / a0; a2 = (1 - al) / a0;
    }
    float step(float x) {
        float y = b0 * x + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};
static Sound MakeSound(std::vector<float> buf) {
    Wave w = {};
    w.frameCount = (unsigned int)buf.size();
    w.sampleRate = SR;
    w.sampleSize = 16;
    w.channels = 1;
    // 1) quitar componente continua (DC), 2) normalizar el pico a 0.85 (sin
    //    saturar: la saturacion era lo que hacia sonar "rotos" los sonidos),
    // 3) rampas de entrada/salida para evitar "clicks" al empezar o cortar.
    size_t n = buf.size();
    double mean = 0;
    for (float v : buf) mean += v;
    mean /= (n ? n : 1);
    float peak = 1e-6f;
    for (float& v : buf) { v -= (float)mean; peak = fmaxf(peak, fabsf(v)); }
    float gain = 0.85f / peak;
    size_t fin = (size_t)(0.002f * SR), fout = (size_t)(0.008f * SR);
    short* data = (short*)MemAlloc((unsigned int)(n * sizeof(short)));
    for (size_t i = 0; i < n; i++) {
        float v = buf[i] * gain;
        if (i < fin) v *= (float)i / fin;
        if (i + fout > n) v *= (float)(n - i) / fout;
        data[i] = (short)(Clamp(v, -1.0f, 1.0f) * 32000.0f);
    }
    w.data = data;
    if (gExportDir) ExportWave(w, TextFormat("%s/%02d_%s.wav", gExportDir, gExportIndex++, gLabel));
    Sound s = LoadSoundFromWave(w);
    UnloadWave(w);
    return s;
}

// Disparo: ruido filtrado con envolvente exponencial + golpe grave
static Sound SynthShot(float dur, float decay, float lp0, float lp1, float thump, float thumpAmp, float noiseAmp) {
    int n = (int)(dur * SR);
    std::vector<float> b(n);
    float y = 0, y2 = 0, ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float env = expf(-t * decay);
        float a = lp0 + (lp1 - lp0) * fminf(1.0f, t / dur);
        y += a * (Rnd() - y);
        y2 += a * (y - y2);
        float f = 40.0f + thump * expf(-t * 25.0f);
        ph += f / SR;
        float th = sinf(ph * 2 * PI) * expf(-t * 14.0f);
        float click = (i < 40) ? Rnd() * (1.0f - i / 40.0f) : 0.0f;
        b[i] = (y2 * noiseAmp * 2.2f + th * thumpAmp) * env + click * 0.6f;
    }
    return MakeSound(b);
}

// Gemido de zombie: onda diente de sierra con vibrato, filtrada (formante)
static Sound SynthGroan(float dur, float f0, float vibr, float rough) {
    int n = (int)(dur * SR);
    std::vector<float> b(n);
    // Modelo fuente-filtro de la voz: pulsos de la "garganta" (f0 grave con
    // temblor irregular) + aliento, pasados por dos formantes (vocal "oo" -> "aa").
    float ph = 0, src = 0, jitter = 0, body = 0;
    BandPass F1(420, 4.5f), F2(880, 5.0f), F1b(620, 4.5f), F2b(1080, 5.0f);
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR, u = t / dur;
        float env = fminf(1.0f, t / 0.25f) * powf(fminf(1.0f, (dur - t) / 0.5f), 1.5f);
        env *= 0.75f + 0.25f * sinf(t * vibr * 2 * PI) * sinf(t * 2.3f * 2 * PI + 1.0f);   // temblor irregular
        jitter = jitter * 0.999f + Rnd() * 0.002f;                                           // la voz no es estable
        float f = f0 * (1.05f - 0.25f * u) * (1.0f + jitter * rough);
        ph += f / SR;
        float saw = 2.0f * (ph - floorf(ph + 0.5f));
        src += 0.35f * (saw - src);                                    // suaviza el pulso (menos zumbido)
        float growl = 1.0f + 0.35f * sinf(ph * PI);                    // sub-armonico: aspereza
        float x = src * growl * 0.8f + Rnd() * 0.25f;                  // + aliento
        float vowel = u;                                               // de "oo" a "aa"
        float y = (F1.step(x) * (1 - vowel) + F1b.step(x) * vowel) + 0.55f * (F2.step(x) * (1 - vowel) + F2b.step(x) * vowel);
        body += 0.05f * (x - body);                                    // pecho (graves)
        b[i] = (y * 1.4f + body * 0.5f) * env;
    }
    return MakeSound(b);
}

static Sound SynthTone(std::vector<float> freqs, std::vector<float> starts, float noteDur, float decay, float vol, bool square = false) {
    float total = 0;
    for (float s : starts) total = fmaxf(total, s + noteDur);
    int n = (int)(total * SR);
    std::vector<float> b(n, 0.0f);
    for (size_t k = 0; k < freqs.size(); k++) {
        int s0 = (int)(starts[k] * SR);
        for (int i = 0; i < (int)(noteDur * SR) && s0 + i < n; i++) {
            float t = (float)i / SR;
            float env = expf(-t * decay) * fminf(1.0f, t * 400.0f);
            float w = sinf(2 * PI * freqs[k] * t);
            if (square) w = w > 0 ? 0.6f : -0.6f;
            w += 0.3f * sinf(2 * PI * freqs[k] * 2.01f * t);
            b[s0 + i] += w * env * vol;
        }
    }
    return MakeSound(b);
}

static Sound SynthNoiseBurst(float dur, float decay, float lp, float vol, float lowFreq = 0, float lowAmp = 0) {
    int n = (int)(dur * SR);
    std::vector<float> b(n);
    float y = 0, ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        y += lp * (Rnd() - y);
        float env = expf(-t * decay);
        ph += lowFreq / SR;
        b[i] = (y * vol * 2.0f + sinf(ph * 2 * PI) * lowAmp) * env;
    }
    return MakeSound(b);
}

static Sound SynthExplosion() {
    int n = (int)(1.6f * SR);
    std::vector<float> b(n);
    float y = 0, y2 = 0, ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float a = 0.35f * expf(-t * 2.5f) + 0.015f;
        y += a * (Rnd() - y);
        y2 += a * (y - y2);
        ph += (55.0f * expf(-t * 1.5f) + 25.0f) / SR;
        float env = expf(-t * 2.6f);
        b[i] = (y2 * 3.0f + sinf(ph * 2 * PI) * 0.9f) * env;
    }
    return MakeSound(b);
}

static Sound SynthWind() {
    float dur = 8.0f;
    int n = (int)(dur * SR);
    std::vector<float> b(n);
    float y = 0, y2 = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float m = 0.5f + 0.3f * sinf(t * 2 * PI / dur) + 0.2f * sinf(t * 2 * PI * 3 / dur);
        float a = 0.01f + 0.02f * m;
        y += a * (Rnd() - y);
        y2 += a * (y - y2);
        float fade = fminf(1.0f, fminf(t, dur - t) / 0.5f);
        b[i] = y2 * 9.0f * m * fade;
    }
    return MakeSound(b);
}

static Sound SynthReload() {
    int n = (int)(0.55f * SR);
    std::vector<float> b(n, 0);
    float times[3] = {0.0f, 0.22f, 0.40f};
    float freqs[3] = {2200, 1500, 2800};
    for (int k = 0; k < 3; k++) {
        int s0 = (int)(times[k] * SR);
        for (int i = 0; i < 1800 && s0 + i < n; i++) {
            float t = (float)i / SR;
            b[s0 + i] += (Rnd() * 0.5f + sinf(2 * PI * freqs[k] * t) * 0.5f) * expf(-t * 90.0f) * 0.8f;
        }
    }
    return MakeSound(b);
}

static Sound SynthWhoosh(float dur) {
    int n = (int)(dur * SR);
    std::vector<float> b(n);
    float y = 0, y2 = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float a = 0.02f + 0.25f * sinf(PI * t / dur);
        y += a * (Rnd() - y);
        y2 += a * (y - y2);
        b[i] = (y - y2) * 2.5f * sinf(PI * t / dur);
    }
    return MakeSound(b);
}

static void Pool(Sound* dst, int count, Sound base) {
    dst[0] = base;
    for (int i = 1; i < count; i++) dst[i] = LoadSoundAlias(base);
}

void PlaySfx(Sound* pool, int count, float vol, float pitchVar) {
    for (int i = 0; i < count; i++) {
        if (!IsSoundPlaying(pool[i]) || i == count - 1) {
            SetSoundVolume(pool[i], vol);
            SetSoundPitch(pool[i], 1.0f + Frand(-pitchVar, pitchVar));
            PlaySound(pool[i]);
            return;
        }
    }
}
void PlaySfx1(Sound s, float vol, float pitch) {
    SetSoundVolume(s, vol);
    SetSoundPitch(s, pitch);
    PlaySound(s);
}

// Paso sobre tierra: "crujido" = ruido con filtro pasa-altos (sin golpe grave)
static Sound SynthStep(float bright) {
    int n = (int)(0.07f * SR);
    std::vector<float> b(n);
    // pasa-banda simple: (ruido suavizado) - (ruido muy suavizado) => ~300-1500 Hz
    float lp1 = 0, lp2 = 0, a1 = 0.18f + 0.1f * bright;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float x = Rnd() * (0.6f + 0.4f * Rnd());
        lp1 += a1 * (x - lp1);
        lp2 += 0.03f * (lp1 - lp2);
        b[i] = (lp1 - lp2) * expf(-t * 60.0f);
    }
    return MakeSound(b);
}

// Impacto en carne: golpe sordo corto (en vez del "beep" anterior)
static Sound SynthThud(float freq) {
    int n = (int)(0.09f * SR);
    std::vector<float> b(n);
    float y = 0, ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        y += 0.2f * (Rnd() - y);
        ph += (freq * (1.0f - 0.5f * t / 0.09f)) / SR;
        b[i] = (y * 1.5f + sinf(ph * 2 * PI) * 0.8f) * expf(-t * 45.0f);
    }
    return MakeSound(b);
}

#define LABEL(x) gLabel = x;
static void LoadSounds() {
    LABEL("pistola") Pool(A.sPistol, 4, SynthShot(0.35f, 14.0f, 0.55f, 0.08f, 160, 0.9f, 0.9f));
    LABEL("escopeta") Pool(A.sShotgun, 3, SynthShot(0.7f, 6.5f, 0.45f, 0.03f, 120, 1.2f, 1.2f));
    LABEL("rifle") Pool(A.sRifle, 5, SynthShot(0.25f, 18.0f, 0.65f, 0.12f, 180, 0.7f, 0.8f));
    LABEL("fusil") Pool(A.sSniper, 2, SynthShot(1.0f, 4.5f, 0.6f, 0.02f, 90, 1.3f, 1.2f));
    LABEL("recarga") A.sReload = SynthReload();
    LABEL("sin_balas") A.sEmpty = SynthTone({2600}, {0}, 0.05f, 80, 0.5f, true);
    LABEL("impacto") Pool(A.sHit, 3, SynthThud(170));
    LABEL("disparo_cabeza") A.sHeadshot = SynthTone({2600, 3900}, {0, 0.03f}, 0.15f, 30, 0.45f);
    LABEL("baja") A.sKill = SynthThud(90);
    float f0s[6] = {92, 78, 105, 70, 115, 85};
    for (int i = 0; i < 6; i++) { LABEL("gemido_zombie") A.sGroan[i] = SynthGroan(Frand(1.3f, 2.0f), f0s[i], Frand(4, 7), Frand(1, 3)); }
    LABEL("dano_jugador") A.sHurt = SynthNoiseBurst(0.35f, 10, 0.08f, 0.8f, 70, 1.0f);
    LABEL("explosion") A.sExplosion[0] = SynthExplosion();
    A.sExplosion[1] = LoadSoundAlias(A.sExplosion[0]);
    LABEL("compra") A.sBuy = SynthTone({880, 1320, 1760}, {0, 0.08f, 0.16f}, 0.35f, 9, 0.35f);
    LABEL("sin_fichas") A.sDeny = SynthTone({180, 150}, {0, 0.12f}, 0.12f, 20, 0.35f, true);
    LABEL("inicio_oleada") A.sWaveStart = SynthTone({110, 165, 220.5f, 82.5f}, {0, 0, 0.02f, 0.0f}, 3.0f, 1.4f, 0.4f);
    LABEL("fin_oleada") A.sWaveEnd = SynthTone({523, 659, 784, 1046}, {0, 0.12f, 0.24f, 0.36f}, 0.8f, 4, 0.3f);
    for (int i = 0; i < 4; i++) { LABEL("paso") A.sStep[i] = SynthStep(0.3f + 0.15f * i); }
    LABEL("lanzar") A.sThrow = SynthWhoosh(0.35f);
    for (int i = 0; i < 3; i++) { LABEL("rebote_granada") A.sBounce[i] = SynthNoiseBurst(0.12f, 40, 0.3f, 0.5f, 200 + 60 * i, 0.5f); }
    LABEL("rugido_jefe") A.sBossRoar = SynthGroan(2.6f, 48, 3.0f, 4);
    LABEL("cambio_arma") A.sSwitch = SynthReload();
    LABEL("viento") A.sWind = SynthWind();
    LABEL("impacto_roca") A.sRockImpact[0] = SynthNoiseBurst(0.5f, 8, 0.2f, 1.0f, 50, 0.9f);
    A.sRockImpact[1] = LoadSoundAlias(A.sRockImpact[0]);

    // Gemidos grabados (assets/sonidos/zombie_00..05.wav): si existen,
    // reemplazan a los sintetizados. Si faltan, el juego usa los generados.
    for (int i = 0; i < 6; i++) {
        const char* path = TextFormat("assets/sonidos/zombie_%02d.wav", i);
        if (!FileExists(path)) continue;
        Sound s = LoadSound(path);
        if (!IsSoundValid(s)) continue;
        UnloadSound(A.sGroan[i]);
        A.sGroan[i] = s;
    }
    // Voces de cada tipo de mutante (assets/sonidos/<prefijo>_NN.wav). El Caminante y el
    // Tanque usan los gemidos de zombie (el Tanque, mas graves al reproducirlos). Si un tipo
    // no tiene archivos, usa tambien los gemidos de zombie.
    const char* prefix[5] = {nullptr, "corredor", nullptr, "anima", "jefe"};
    for (int t = 0; t < 5; t++) {
        A.nVoice[t] = 0;
        if (prefix[t]) {
            for (int i = 0; i < 6; i++) {
                const char* path = TextFormat("assets/sonidos/%s_%02d.wav", prefix[t], i);
                if (!FileExists(path)) continue;
                Sound s = LoadSound(path);
                if (IsSoundValid(s)) A.sVoice[t][A.nVoice[t]++] = s;
            }
        }
        if (A.nVoice[t] == 0) {
            for (int i = 0; i < 6; i++) A.sVoice[t][i] = A.sGroan[i];
            A.nVoice[t] = 6;
        }
    }
    A.sBossRoar = A.sVoice[4][0];   // el rugido del jefe es su primer clip
}

// =====================================================================
//  Texturas procedurales (ruido de Perlin + patrones)
// =====================================================================
static Texture2D FinishTex(Image img) {
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&t);
    SetTextureFilter(t, TEXTURE_FILTER_ANISOTROPIC_8X);
    SetTextureWrap(t, TEXTURE_WRAP_REPEAT);
    return t;
}

// Mezcla dos colores segun ruido de Perlin
static Image NoiseImage(int size, Color a, Color b, float scale, int ox) {
    Image n = GenImagePerlinNoise(size, size, ox, ox * 3, scale);
    Image n2 = GenImagePerlinNoise(size, size, ox * 7 + 50, ox, scale * 4);
    Color* p = LoadImageColors(n);
    Color* p2 = LoadImageColors(n2);
    Image out = GenImageColor(size, size, BLACK);
    Color* o = (Color*)out.data;
    for (int i = 0; i < size * size; i++) {
        float t = (p[i].r / 255.0f) * 0.75f + (p2[i].r / 255.0f) * 0.25f;
        o[i] = ColorLerp(a, b, t);
        o[i].a = 255;
    }
    UnloadImageColors(p);
    UnloadImageColors(p2);
    UnloadImage(n);
    UnloadImage(n2);
    return out;
}

static Texture2D MakeWood() {
    Image img = NoiseImage(256, Color{92, 62, 38, 255}, Color{140, 98, 60, 255}, 1.5f, 11);
    Color* o = (Color*)img.data;
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            float grain = 0.85f + 0.15f * sinf(y * 0.9f + sinf(x * 0.05f) * 3.0f);
            Color& c = o[y * 256 + x];
            c.r = (unsigned char)(c.r * grain); c.g = (unsigned char)(c.g * grain); c.b = (unsigned char)(c.b * grain);
            if (x % 64 < 3) { c.r /= 2; c.g /= 2; c.b /= 2; }  // separacion de tablones
        }
    return FinishTex(img);
}

static Texture2D MakeMetal() {
    Image img = NoiseImage(256, Color{78, 84, 90, 255}, Color{120, 126, 130, 255}, 3.0f, 21);
    Color* o = (Color*)img.data;
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            Color& c = o[y * 256 + x];
            if (x % 128 < 2 || y % 128 < 2) { c.r = c.r * 6 / 10; c.g = c.g * 6 / 10; c.b = c.b * 6 / 10; }
            int rx = x % 128, ry = y % 128;
            if ((rx - 8) * (rx - 8) + (ry - 8) * (ry - 8) < 9) { c.r = 160; c.g = 165; c.b = 170; }  // remaches
        }
    // manchas de oxido
    Image rust = GenImagePerlinNoise(256, 256, 99, 3, 5.0f);
    Color* r = LoadImageColors(rust);
    for (int i = 0; i < 256 * 256; i++)
        if (r[i].r > 165) o[i] = ColorLerp(o[i], Color{130, 70, 35, 255}, (r[i].r - 165) / 90.0f);
    UnloadImageColors(r);
    UnloadImage(rust);
    return FinishTex(img);
}

static Texture2D MakeCalamina() {  // chapa de zinc corrugada (tipica de las salitreras)
    Image img = NoiseImage(256, Color{120, 118, 112, 255}, Color{165, 160, 150, 255}, 2.0f, 31);
    Color* o = (Color*)img.data;
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            float s = 0.75f + 0.25f * sinf(x * 2 * PI / 16.0f);
            Color& c = o[y * 256 + x];
            c.r = (unsigned char)(c.r * s); c.g = (unsigned char)(c.g * s); c.b = (unsigned char)(c.b * s);
        }
    Image rust = GenImagePerlinNoise(256, 256, 7, 77, 4.0f);
    Color* r = LoadImageColors(rust);
    for (int i = 0; i < 256 * 256; i++)
        if (r[i].r > 140) o[i] = ColorLerp(o[i], Color{140, 72, 30, 255}, fminf(1.0f, (r[i].r - 140) / 70.0f));
    UnloadImageColors(r);
    UnloadImage(rust);
    return FinishTex(img);
}

static Texture2D MakeConcrete() {
    Image img = NoiseImage(256, Color{150, 140, 125, 255}, Color{196, 186, 168, 255}, 6.0f, 41);
    Color* o = (Color*)img.data;
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++)
            if (y % 64 < 2 || (x + (y / 64) * 32) % 128 < 2) {  // ladrillos de adobe
                Color& c = o[y * 256 + x];
                c.r = c.r * 7 / 10; c.g = c.g * 7 / 10; c.b = c.b * 7 / 10;
            }
    return FinishTex(img);
}

static Texture2D MakeSand() {
    Image img = NoiseImage(512, Color{176, 138, 92, 255}, Color{220, 184, 132, 255}, 4.0f, 3);
    Color* o = (Color*)img.data;
    for (int i = 0; i < 512 * 512; i++) {  // granos
        float g = 1.0f + Rnd() * 0.06f;
        o[i].r = (unsigned char)Clamp(o[i].r * g, 0, 255);
        o[i].g = (unsigned char)Clamp(o[i].g * g, 0, 255);
        o[i].b = (unsigned char)Clamp(o[i].b * g, 0, 255);
    }
    return FinishTex(img);
}

static Texture2D MakeGrainy(Color a, Color b, float scale, int seed) {
    Image img = NoiseImage(512, a, b, scale, seed);
    Color* o = (Color*)img.data;
    for (int i = 0; i < 512 * 512; i++) {
        float g = 1.0f + Rnd() * 0.08f;
        o[i].r = (unsigned char)Clamp(o[i].r * g, 0, 255);
        o[i].g = (unsigned char)Clamp(o[i].g * g, 0, 255);
        o[i].b = (unsigned char)Clamp(o[i].b * g, 0, 255);
    }
    return FinishTex(img);
}

// =====================================================================
//  Malla de caja con coordenadas UV proporcionales al tamano (para que
//  la textura no se estire: uv = metros * uvPerMeter)
// =====================================================================
Mesh GenBoxMeshUV(Vector3 s, float k) {
    Mesh m = {};
    m.vertexCount = 24;
    m.triangleCount = 12;
    m.vertices = (float*)MemAlloc(24 * 3 * sizeof(float));
    m.normals = (float*)MemAlloc(24 * 3 * sizeof(float));
    m.texcoords = (float*)MemAlloc(24 * 2 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(36 * sizeof(unsigned short));
    float hx = s.x / 2, hy = s.y / 2, hz = s.z / 2;
    // cada cara: normal, eje u, eje v (en vectores) y dimensiones
    struct Face { Vector3 n, u, v; float du, dv; };
    Face f[6] = {
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}, s.x, s.y},  {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}, s.x, s.y},
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}, s.z, s.y}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}, s.z, s.y},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}, s.x, s.z}, {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}, s.x, s.z},
    };
    Vector3 half = {hx, hy, hz};
    for (int i = 0; i < 6; i++) {
        Vector3 c = {f[i].n.x * half.x, f[i].n.y * half.y, f[i].n.z * half.z};
        float su = f[i].du / 2, sv = f[i].dv / 2;
        float cu[4] = {-1, 1, 1, -1}, cv[4] = {-1, -1, 1, 1};
        for (int j = 0; j < 4; j++) {
            Vector3 p = Vector3Add(c, Vector3Add(Vector3Scale(f[i].u, cu[j] * su), Vector3Scale(f[i].v, cv[j] * sv)));
            int vi = i * 4 + j;
            m.vertices[vi * 3 + 0] = p.x; m.vertices[vi * 3 + 1] = p.y; m.vertices[vi * 3 + 2] = p.z;
            m.normals[vi * 3 + 0] = f[i].n.x; m.normals[vi * 3 + 1] = f[i].n.y; m.normals[vi * 3 + 2] = f[i].n.z;
            m.texcoords[vi * 2 + 0] = (cu[j] * 0.5f + 0.5f) * f[i].du * k;
            m.texcoords[vi * 2 + 1] = (1.0f - (cv[j] * 0.5f + 0.5f)) * f[i].dv * k;
        }
        unsigned short b = (unsigned short)(i * 4);
        unsigned short idx[6] = {b, (unsigned short)(b + 1), (unsigned short)(b + 2), b, (unsigned short)(b + 2), (unsigned short)(b + 3)};
        memcpy(&m.indices[i * 6], idx, sizeof(idx));
    }
    UploadMesh(&m, false);
    return m;
}

// =====================================================================
//  Modelos
// =====================================================================
static void ApplyLit(Model& m) {
    for (int i = 0; i < m.materialCount; i++) m.materials[i].shader = A.lit;
}

Model* GetModel(const std::string& name) {
    auto it = gModels.find(name);
    if (it != gModels.end()) return it->second;
    std::string path = "assets/" + name + ".glb";
    Model* m = new Model(LoadModel(path.c_str()));
    ApplyLit(*m);
    gModels[name] = m;
    return m;
}

// Clasifica las mallas del personaje segun su caja envolvente
CharModel* GetChar(const std::string& name) {
    auto it = gChars.find(name);
    if (it != gChars.end()) return it->second;
    CharModel* c = new CharModel();
    std::string path = "assets/graveyard/" + name + ".glb";
    c->model = LoadModel(path.c_str());
    ApplyLit(c->model);
    for (int i = 0; i < PART_COUNT; i++) { c->meshOf[i] = -1; c->pivot[i] = {0, 0, 0}; }
    BoundingBox all = GetModelBoundingBox(c->model);
    c->height = all.max.y;
    float bestTop = -1; int headMesh = -1;
    for (int i = 0; i < c->model.meshCount; i++) {
        BoundingBox b = GetMeshBoundingBox(c->model.meshes[i]);
        Vector3 ctr = Vector3Scale(Vector3Add(b.min, b.max), 0.5f);
        Vector3 sz = Vector3Subtract(b.max, b.min);
        if (b.max.y < 0.3f && sz.y < 0.3f) {                       // pierna
            int part = ctr.x > 0 ? PART_LEG_L : PART_LEG_R;
            c->meshOf[part] = i;
            c->pivot[part] = {ctr.x, b.max.y - 0.03f, ctr.z};
        } else if (fabsf(ctr.x) > 0.15f && sz.x > 0.2f) {          // brazo
            int part = ctr.x > 0 ? PART_ARM_L : PART_ARM_R;
            c->meshOf[part] = i;
            c->pivot[part] = {ctr.x > 0 ? b.min.x + 0.02f : b.max.x - 0.02f, (b.min.y + b.max.y) * 0.5f, ctr.z};
        } else if (b.max.y > bestTop) {
            if (headMesh >= 0) { c->meshOf[PART_TORSO] = headMesh; }
            bestTop = b.max.y; headMesh = i;
            c->pivot[PART_HEAD] = {ctr.x, b.min.y, ctr.z};
        } else {
            c->meshOf[PART_TORSO] = i;
        }
    }
    c->meshOf[PART_HEAD] = headMesh;
    gChars[name] = c;
    return c;
}

void SetLitEmissive(float e) { SetShaderValue(A.lit, A.locEmissive, &e, SHADER_UNIFORM_FLOAT); }

// =====================================================================
//  Texto
// =====================================================================
void DrawTextL(Font f, const char* t, float x, float y, float s, Color c, float sp) { DrawTextEx(f, t, {x, y}, s, sp, c); }
void DrawTextC(Font f, const char* t, float x, float y, float s, Color c, float sp) {
    Vector2 m = MeasureTextEx(f, t, s, sp);
    DrawTextEx(f, t, {roundf(x - m.x / 2), roundf(y)}, s, sp, c);
}
void DrawTextR(Font f, const char* t, float x, float y, float s, Color c, float sp) {
    Vector2 m = MeasureTextEx(f, t, s, sp);
    DrawTextEx(f, t, {roundf(x - m.x), roundf(y)}, s, sp, c);
}

static Font LoadFontSpanish(const char* path, int size) {
    // ASCII + caracteres del espanol
    std::vector<int> cps;
    for (int c = 32; c < 127; c++) cps.push_back(c);
    int extra[] = {0xE1, 0xE9, 0xED, 0xF3, 0xFA, 0xF1, 0xC1, 0xC9, 0xCD, 0xD3, 0xDA, 0xD1, 0xBF, 0xA1, 0xFC, 0xDC, 0xB0, 0xB7, 0xB2, 0xB3, 0xD7, 0x2192, 0x2022, 0x221A, 0x03B1, 0x03B8, 0x03C9, 0x0394, 0x00BD};
    for (int c : extra) cps.push_back(c);
    Font f = LoadFontEx(path, size, cps.data(), (int)cps.size());
    GenTextureMipmaps(&f.texture);
    SetTextureFilter(f.texture, TEXTURE_FILTER_TRILINEAR);
    return f;
}

// =====================================================================
void LoadAssets() {
    A.lit = LoadShaderFromMemory(LIT_VS, LIT_FS);
    A.lit.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(A.lit, "matModel");
    A.lit.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(A.lit, "matNormal");
    A.locViewPos = GetShaderLocation(A.lit, "viewPos");
    A.lit.locs[SHADER_LOC_VECTOR_VIEW] = A.locViewPos;
    A.locSunDir = GetShaderLocation(A.lit, "sunDir");
    A.locSunColor = GetShaderLocation(A.lit, "sunColor");
    A.locAmbient = GetShaderLocation(A.lit, "ambient");
    A.locFogColor = GetShaderLocation(A.lit, "fogColor");
    A.locFogDensity = GetShaderLocation(A.lit, "fogDensity");
    A.locFlashOn = GetShaderLocation(A.lit, "flashOn");
    A.locFlashPos = GetShaderLocation(A.lit, "flashPos");
    A.locFlashDir = GetShaderLocation(A.lit, "flashDir");
    A.locLightCount = GetShaderLocation(A.lit, "lightCount");
    A.locEmissive = GetShaderLocation(A.lit, "emissive");
    for (int i = 0; i < MAX_LIGHTS; i++) {
        A.locLightPos[i] = GetShaderLocation(A.lit, TextFormat("lightPos[%d]", i));
        A.locLightColor[i] = GetShaderLocation(A.lit, TextFormat("lightColor[%d]", i));
        A.locLightRadius[i] = GetShaderLocation(A.lit, TextFormat("lightRadius[%d]", i));
    }
    SetLitEmissive(0.0f);

    A.fontTitle = LoadFontSpanish("assets/fonts/BebasNeue.ttf", 128);
    A.fontBody = LoadFontSpanish("assets/fonts/RobotoCondensed.ttf", 48);

    Image blob = GenImageGradientRadial(64, 64, 0.0f, Color{0, 0, 0, 170}, Color{0, 0, 0, 0});
    A.texBlob = LoadTextureFromImage(blob);
    UnloadImage(blob);
    SetTextureFilter(A.texBlob, TEXTURE_FILTER_BILINEAR);
    Image vig = GenImageGradientRadial(256, 256, 0.35f, Color{0, 0, 0, 0}, Color{0, 0, 0, 255});
    A.texVignette = LoadTextureFromImage(vig);
    UnloadImage(vig);
    SetTextureFilter(A.texVignette, TEXTURE_FILTER_BILINEAR);
    Image white = GenImageColor(4, 4, WHITE);
    A.texWhite = LoadTextureFromImage(white);
    UnloadImage(white);

    A.texSand = MakeSand();
    A.texRock = MakeGrainy(Color{60, 50, 44, 255}, Color{112, 96, 82, 255}, 5.0f, 61);
    A.texDirt = MakeGrainy(Color{58, 44, 34, 255}, Color{96, 74, 56, 255}, 3.0f, 71);
    A.texWood = MakeWood();
    A.texPlank = A.texWood;
    A.texMetal = MakeMetal();
    A.texCalamina = MakeCalamina();
    A.texConcrete = MakeConcrete();

    A.meshQuad = GenMeshPlane(1, 1, 1, 1);
    A.meshUnitCube = GenMeshCube(1, 1, 1);
    A.matBlob = LoadMaterialDefault();
    A.matBlob.maps[MATERIAL_MAP_DIFFUSE].texture = A.texBlob;

    LoadSounds();

    // Precarga de personajes (para que no haya tirones al aparecer)
    const char* chars[] = {"character-zombie", "character-skeleton", "character-keeper", "character-ghost", "character-vampire"};
    for (auto n : chars) GetChar(n);
    // Precarga de modelos que antes se leian del disco la primera vez que
    // aparecian en partida (provocaba un tiron): armas, granada, roca, caja.
    const char* models[] = {"blaster/blaster-b", "blaster/blaster-g", "blaster/blaster-q", "blaster/blaster-f",
                            "blaster/grenade-a", "blaster/clip-large", "blaster/crate-wide", "survival/rock-c"};
    for (auto m : models) GetModel(m);
}

void UnloadAssets() {
    for (auto& kv : gModels) { UnloadModel(*kv.second); delete kv.second; }
    for (auto& kv : gChars) { UnloadModel(kv.second->model); delete kv.second; }
    gModels.clear();
    gChars.clear();
    UnloadShader(A.lit);
    UnloadFont(A.fontTitle);
    UnloadFont(A.fontBody);
}
