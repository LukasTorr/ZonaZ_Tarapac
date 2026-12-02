// =====================================================================
//  audio3d.cpp - Sonido posicional: cada sonido sale de un punto del
//  mundo. Se calcula respecto de la camara (el "oyente"):
//    - atenuacion por distancia:  a = 1 / (1 + (d/8)^2) * (1 - d/dMax)
//    - paneo izquierda/derecha:   x = (P - O)/|P - O| · R   (R = vector derecho)
//    - sonido detras del jugador: un poco mas bajo
//  Los gemidos quedan "pegados" a su zombie y se recalculan cada cuadro.
// =====================================================================
#include "game.h"
#include <cmath>

// Calcula atenuacion (0..1) y paneo (0..1, 0.5 = centro) para un punto
static void Spatial(Vector3 pos, float maxDist, float* att, float* pan) {
    Camera3D cam = GetPlayerCamera(G.player);
    Vector3 F = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 R = Vector3Normalize(Vector3CrossProduct(F, {0, 1, 0}));
    Vector3 d = Vector3Subtract(pos, cam.position);
    float dist = Vector3Length(d);
    float a = 1.0f / (1.0f + (dist / 8.0f) * (dist / 8.0f));
    a *= Clamp(1.0f - dist / maxDist, 0.0f, 1.0f);
    float x = 0, front = 1;
    if (dist > 0.01f) {
        x = Vector3DotProduct(d, R) / dist;       // +1 derecha, -1 izquierda
        front = Vector3DotProduct(d, F) / dist;   // +1 adelante, -1 atras
    }
    if (front < 0) a *= 1.0f + 0.25f * front;     // detras: hasta 25% mas bajo
    // En raylib 5.5 el paneo 1.0 corresponde al canal izquierdo
    float p = 0.5f - 0.42f * x;
    if (S.swapStereo) p = 1.0f - p;
    *att = a;
    *pan = p;
}

void PlaySfxAt(Sound* pool, int count, Vector3 pos, float vol, float pitch, float pitchVar, float maxDist) {
    float att, pan;
    Spatial(pos, maxDist, &att, &pan);
    if (att < 0.01f) return;
    for (int i = 0; i < count; i++) {
        if (!IsSoundPlaying(pool[i]) || i == count - 1) {
            SetSoundVolume(pool[i], vol * att);
            SetSoundPan(pool[i], pan);
            SetSoundPitch(pool[i], pitch + Frand(-pitchVar, pitchVar));
            PlaySound(pool[i]);
            return;
        }
    }
}

// ---------------------------------------------------------------------
//  Voces de enemigos: copias (alias) de cada gemido que siguen al zombie
// ---------------------------------------------------------------------
// Cada tipo de mutante tiene sus propios clips (A.sVoice[tipo]); de cada clip hay
// varias copias para que varios mutantes del mismo tipo puedan sonar a la vez.
struct Voice { Sound s; int type; int clip; int owner; float base; };
constexpr int ALIASES_PER_CLIP = 3;
static std::vector<Voice> gVoices;

void InitVoices() {
    gVoices.clear();
    for (int t = 0; t < E_TYPE_COUNT; t++)
        for (int c = 0; c < A.nVoice[t]; c++)
            for (int k = 0; k < ALIASES_PER_CLIP; k++) gVoices.push_back({LoadSoundAlias(A.sVoice[t][c]), t, c, -1, 0});
    TraceLog(LOG_INFO, "VOCES: caminante=%d corredor=%d tanque=%d anima=%d jefe=%d clips (%d copias en total)",
             A.nVoice[0], A.nVoice[1], A.nVoice[2], A.nVoice[3], A.nVoice[4], (int)gVoices.size());
}

static Vector3 VoicePos(const Enemy& e) {
    return Vector3Add(e.pos, {0, ENEMY_DEFS[e.type].scale * 0.6f, 0});   // la boca, aprox.
}

// roar = rugido del jefe (su primer clip); si no, un clip al azar del tipo del mutante
bool PlayEnemyVoice(int enemyIndex, bool roar, float vol, float pitch) {
    if (enemyIndex < 0 || enemyIndex >= (int)G.enemies.size()) return false;
    int type = G.enemies[enemyIndex].type;
    int n = A.nVoice[type];
    if (n <= 0) return false;
    int first = roar ? 0 : GetRandomValue(0, n - 1);
    for (int tries = 0; tries < n; tries++) {
        int clip = (first + tries) % n;
        for (auto& v : gVoices) {
            if (v.type != type || v.clip != clip || IsSoundPlaying(v.s)) continue;
            float att, pan;
            Spatial(VoicePos(G.enemies[enemyIndex]), 45.0f, &att, &pan);
            v.owner = enemyIndex;
            v.base = vol;
            SetSoundVolume(v.s, vol * att);
            SetSoundPan(v.s, pan);
            SetSoundPitch(v.s, pitch);
            PlaySound(v.s);
            return true;
        }
    }
    return false;
}

// Cada cuadro: el sonido sigue la posicion actual de su zombie
void UpdateVoices() {
    for (auto& v : gVoices) {
        if (v.owner < 0) continue;
        if (!IsSoundPlaying(v.s)) { v.owner = -1; continue; }
        if (v.owner >= (int)G.enemies.size() || G.enemies[v.owner].state == EN_DEAD) {
            StopSound(v.s);
            v.owner = -1;
            continue;
        }
        float att, pan;
        Spatial(VoicePos(G.enemies[v.owner]), 45.0f, &att, &pan);
        SetSoundVolume(v.s, v.base * att);
        SetSoundPan(v.s, pan);
    }
}

void StopAllVoices() {
    for (auto& v : gVoices) { StopSound(v.s); v.owner = -1; }
}
