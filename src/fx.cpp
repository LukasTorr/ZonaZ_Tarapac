// =====================================================================
//  fx.cpp - Particulas (cinematica con gravedad y rotacion), trazadoras,
//  textos flotantes (proyeccion mundo -> pantalla) y luces temporales.
// =====================================================================
#include "game.h"
#include <cmath>
#include <algorithm>

static Color KindColor(ParticleKind k) {
    switch (k) {
        case PK_BLOOD: return Color{(unsigned char)GetRandomValue(90, 140), 10, 12, 255};
        case PK_DUST: return Color{170, 150, 120, 200};
        case PK_SPARK: return Color{255, (unsigned char)GetRandomValue(180, 240), 120, 255};
        case PK_FIRE: return Color{255, (unsigned char)GetRandomValue(100, 200), 40, 255};
        case PK_SMOKE: return Color{60, 58, 56, 200};
        case PK_SHELL: return Color{220, 180, 70, 255};
        case PK_DIRT: return Color{110, 85, 60, 255};
        case PK_GHOST: return Color{160, 230, 255, 200};
        case PK_ROCK: return Color{140, 115, 95, 255};
    }
    return WHITE;
}

void SpawnParticles(ParticleKind k, Vector3 pos, int n, Vector3 baseVel, float spread) {
    if (G.particles.size() > 1500) return;
    for (int i = 0; i < n; i++) {
        Particle p = {};
        p.kind = k;
        p.pos = pos;
        Vector3 rv = {Frand(-1, 1), Frand(-1, 1), Frand(-1, 1)};
        p.vel = Vector3Add(baseVel, Vector3Scale(rv, spread));
        p.color = KindColor(k);
        p.gravity = !(k == PK_SMOKE || k == PK_GHOST || k == PK_FIRE);
        p.maxLife = p.life = (k == PK_SMOKE ? Frand(1.2f, 2.4f) : k == PK_FIRE ? Frand(0.3f, 0.7f) : k == PK_SPARK ? Frand(0.15f, 0.4f) : Frand(0.5f, 1.1f));
        p.size = (k == PK_SMOKE ? Frand(0.5f, 1.0f) : k == PK_FIRE ? Frand(0.25f, 0.5f) : k == PK_SPARK ? 0.04f : k == PK_ROCK ? Frand(0.1f, 0.25f) : Frand(0.05f, 0.12f));
        p.rot = Frand(0, 360);
        p.rotVel = Frand(-400, 400);
        G.particles.push_back(p);
    }
}

// Casquillo expulsado: velocidad lineal + velocidad angular (gira en el aire)
void SpawnShell(Vector3 pos, Vector3 right, Vector3 up) {
    Particle p = {};
    p.kind = PK_SHELL;
    p.pos = Vector3Subtract(pos, Vector3Scale(right, 0.05f));
    p.vel = Vector3Add(Vector3Scale(right, -Frand(1.5f, 2.5f)), Vector3Scale(up, Frand(1.5f, 2.5f)));
    p.vel = Vector3Add(p.vel, G.player.vel);
    p.color = KindColor(PK_SHELL);
    p.gravity = true;
    p.life = p.maxLife = 1.2f;
    p.size = 0.03f;
    p.rotVel = Frand(900, 1500);
    G.particles.push_back(p);
}

void AddTracer(Vector3 a, Vector3 b, Color c) { G.tracers.push_back({a, b, 0.06f, c}); }

void AddFloatText(Vector3 pos, const std::string& t, Color c, float size) {
    G.texts.push_back({Vector3Add(pos, {Frand(-0.2f, 0.2f), 0.2f, Frand(-0.2f, 0.2f)}), t, 1.0f, c, size});
}

void AddTempLight(Vector3 pos, Color c, float intensity, float radius, float life) {
    G.tempLights.push_back({pos, ColV(c, intensity), radius, 0, life});
}

void UpdateFx(float dt) {
    for (auto& p : G.particles) {
        p.life -= dt;
        if (p.gravity) p.vel.y -= GRAVITY * dt;            // caida libre
        else if (p.kind == PK_SMOKE || p.kind == PK_FIRE) p.vel.y += 1.5f * dt;   // flotacion
        float drag = (p.kind == PK_SMOKE ? 2.0f : p.kind == PK_FIRE ? 3.0f : 0.4f);
        p.vel = Vector3Scale(p.vel, expf(-drag * dt));     // arrastre del aire
        p.pos = Vector3Add(p.pos, Vector3Scale(p.vel, dt));
        p.rot += p.rotVel * dt;
        if (p.pos.y < 0.02f && p.gravity) {                // rebote inelastico con el suelo
            p.pos.y = 0.02f;
            p.vel.y = -p.vel.y * 0.3f;
            p.vel.x *= 0.5f;
            p.vel.z *= 0.5f;
            p.rotVel *= 0.5f;
        }
    }
    G.particles.erase(std::remove_if(G.particles.begin(), G.particles.end(), [](const Particle& p) { return p.life <= 0; }), G.particles.end());
    for (auto& t : G.tracers) t.life -= dt;
    G.tracers.erase(std::remove_if(G.tracers.begin(), G.tracers.end(), [](const Tracer& t) { return t.life <= 0; }), G.tracers.end());
    for (auto& t : G.texts) { t.life -= dt; t.pos.y += dt * 0.8f; }
    G.texts.erase(std::remove_if(G.texts.begin(), G.texts.end(), [](const FloatText& t) { return t.life <= 0; }), G.texts.end());
    for (auto& l : G.tempLights) l.life -= dt;
    G.tempLights.erase(std::remove_if(G.tempLights.begin(), G.tempLights.end(), [](const LightSrc& l) { return l.life <= 0; }), G.tempLights.end());
}

void DrawFx(const Camera3D& cam) {
    // trazadoras: cilindros delgados que se desvanecen
    for (auto& t : G.tracers) {
        float a = t.life / 0.06f;
        Vector3 d = Vector3Subtract(t.b, t.a);
        float len = Vector3Length(d);
        if (len < 0.5f) continue;
        Vector3 s = Vector3Add(t.a, Vector3Scale(d, 0.15f * (1 - a)));
        Vector3 e = Vector3Add(s, Vector3Scale(Vector3Normalize(d), fminf(len * 0.85f, 14.0f)));
        DrawCylinderEx(s, e, 0.012f, 0.012f, 4, ColorAlpha(t.c, a * 0.8f));
    }
    rlDisableDepthMask();
    for (const Particle& p : G.particles) {
        float a = Clamp(p.life / p.maxLife, 0, 1);
        Color c = p.color;
        float size = p.size;
        if (p.kind == PK_SMOKE) { c.a = (unsigned char)(c.a * a * 0.7f); size *= 1.0f + (1 - a) * 2.0f; }
        else if (p.kind == PK_FIRE) { c = ColorLerp(Color{90, 60, 50, 0}, c, a); size *= 0.5f + a; }
        else if (p.kind == PK_GHOST) c.a = (unsigned char)(200 * a);
        else if (p.kind == PK_BLOOD || p.kind == PK_DUST) c.a = (unsigned char)(c.a * fminf(1.0f, a * 2));
        rlPushMatrix();
        rlTranslatef(p.pos.x, p.pos.y, p.pos.z);
        rlRotatef(p.rot, 0.3f, 1, 0.5f);
        if (p.kind == PK_SHELL) DrawCube({0, 0, 0}, size, size, size * 2.5f, c);
        else DrawCube({0, 0, 0}, size, size, size, c);
        rlPopMatrix();
    }
    rlEnableDepthMask();
}

void DrawFloatTexts(const Camera3D& cam) {
    Vector3 f = Vector3Subtract(cam.target, cam.position);
    for (const FloatText& t : G.texts) {
        if (Vector3DotProduct(Vector3Subtract(t.pos, cam.position), f) <= 0) continue;  // detras de la camara
        Vector2 s = GetWorldToScreen(t.pos, cam);   // proyeccion en perspectiva
        float a = fminf(1.0f, t.life * 2.0f);
        DrawTextC(A.fontTitle, t.text.c_str(), s.x + 2, s.y + 2, t.size, ColorAlpha(BLACK, a * 0.6f));
        DrawTextC(A.fontTitle, t.text.c_str(), s.x, s.y, t.size, ColorAlpha(t.c, a));
    }
}
