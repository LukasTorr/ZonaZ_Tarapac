// =====================================================================
//  game.cpp - Maquina de estados del juego, oleadas, tienda (fichas),
//  iluminacion por cuadro, render de la escena, HUD y menus.
// =====================================================================
#include "game.h"
#include <cmath>
#include <algorithm>

// glClear viene de opengl32 (OpenGL 1.1); se usa para limpiar solo el
// buffer de profundidad antes de dibujar el arma en primera persona.
extern "C" __declspec(dllimport) void __stdcall glClear(unsigned int mask);
#define GL_DEPTH_BUFFER_BIT 0x00000100

Game G;

static bool  gCursorLocked = false;
static float gLevelEndTimer = 0;
static float gDeathTimer = 0;
static Stats gTotal = {};
static std::vector<Vector3> gStars;
static bool  gMenuScene = false;
// modo prueba (capturas automaticas para desarrollo)
static int   gTestFrames = -1, gTestMode = 0, gFrame = 0;
static float gTestYaw = 0;
static const char* gTestOut = "test.png";

static void OpenSettings(GameState from);
static bool ShopButton(Rectangle r, const char* label, bool enabled, float s, Color accent);
static void DrawSupply(float time);
static void HandleSupply();
static std::string gPrompt;   // texto de la caja de suministros
static int  ScreenW() { return GetScreenWidth(); }
static int  ScreenH() { return GetScreenHeight(); }
static float UiScale() { return fminf(ScreenW() / 1280.0f, ScreenH() / 720.0f); }

static std::string FormatInt(int v) {
    std::string s = std::to_string(abs(v));
    std::string out;
    int c = 0;
    for (int i = (int)s.size() - 1; i >= 0; i--) {
        out.insert(out.begin(), s[i]);
        if (++c % 3 == 0 && i > 0) out.insert(out.begin(), '.');
    }
    return v < 0 ? "-" + out : out;
}

void ShowMessage(const std::string& big, const std::string& small, Color c, float dur) {
    G.msg = {big, small, dur, dur, c};
}
void AddFichas(int n, Vector3 where) {
    G.player.fichas += n;
    G.stats.fichasEarned += n;
    if (where.x != 0 || where.y != 0 || where.z != 0) AddFloatText(Vector3Add(where, {0, 0.5f, 0}), "+" + std::to_string(n), Color{255, 205, 90, 255}, 30);
}
void ApplyCameraShake(float amount) { G.player.shake = fminf(1.0f, G.player.shake + amount); }

static void LockCursor(bool lock) {
    if (lock && !gCursorLocked) { DisableCursor(); gCursorLocked = true; G.ignoreMouse = 2; }
    if (!lock && gCursorLocked) { EnableCursor(); gCursorLocked = false; }
}

// =====================================================================
//  Configuracion de niveles / oleadas
// =====================================================================
static int WaveCount(int L, int w) { return 6 + w * 3 + L * 3; }
static int AliveCap(int L, int w) { return 12 + L * 3 + w; }
static float SpawnInterval(int L, int w) { return fmaxf(0.45f, 1.8f - 0.12f * w - 0.15f * L); }
static EnemyType PickType(int L, int w) {
    int r = GetRandomValue(0, 99);
    switch (L) {
        case 0: return (w >= 4 && r < 22) ? E_RUNNER : E_WALKER;
        case 1: return r < 35 ? E_RUNNER : (w >= 4 && r >= 90) ? E_TANK : E_WALKER;
        case 2: return r < 25 ? E_RUNNER : r < 42 ? E_GHOST : (r < 57 && w >= 2) ? E_TANK : E_WALKER;
        default: return r < 30 ? E_RUNNER : r < 45 ? E_GHOST : r < 62 ? E_TANK : E_WALKER;
    }
}

static int AliveEnemies() {
    int n = 0;
    for (auto& e : G.enemies) if (e.state != EN_DEAD && e.state != EN_DYING) n++;
    return n;
}

static void ResetRuntime() {
    StopAllVoices();
    G.enemies.clear();
    G.projectiles.clear();
    G.particles.clear();
    G.tracers.clear();
    G.texts.clear();
    G.tempLights.clear();
    G.msg = {};
}

static void SetupMenuScene() {
    if (G.levelLoaded) FreeLevel(G.level);
    BuildLevel(G.level, 0);
    G.levelLoaded = true;
    G.levelIndex = 0;
    ResetRuntime();
    InitPlayer(G.player, {0, 0, 0}, 0);
    // un grupo de mutantes "posando" para la pantalla de titulo
    Vector3 pts[] = {{-1.5f, 0, 7}, {1.2f, 0, 8.5f}, {3.0f, 0, 6.2f}, {-3.6f, 0, 9.0f}, {0.0f, 0, 11.0f}, {4.8f, 0, 10.0f}, {-5.5f, 0, 6.5f}};
    EnemyType ts[] = {E_WALKER, E_WALKER, E_RUNNER, E_TANK, E_WALKER, E_WALKER, E_RUNNER};
    for (int i = 0; i < 7; i++) {
        SpawnEnemy(ts[i], pts[i], 1, 1);
        Enemy& e = G.enemies.back();
        e.state = EN_CHASE;
        e.pos.y = 0;
        e.yaw = PI + Frand(-0.4f, 0.4f);
    }
    gMenuScene = true;
}

static void RefillAmmo(Player& p) {
    for (int w = 0; w < W_COUNT; w++)
        if (p.weapons[w].owned) {
            p.weapons[w].mag = EffectiveMag(w, p.weapons[w]);
            p.weapons[w].reserve = EffectiveReserve(w, p.weapons[w]);
        }
}

static void StartLevel(int idx) {
    if (G.levelLoaded) FreeLevel(G.level);
    BuildLevel(G.level, idx);
    G.levelLoaded = true;
    G.levelIndex = idx;
    gMenuScene = false;
    Player& p = G.player;
    p.pos = G.level.playerStart;
    p.yaw = G.level.playerYaw;
    p.pitch = 0;
    p.vel = {0, 0, 0};
    p.health = p.maxHealth;
    p.alive = true;
    p.reloadTimer = p.switchTimer = p.grenadeHold = 0;
    p.recoilAngle = p.recoilVel = p.recoilYaw = 0;
    p.hurtFlash = 0;
    p.shake = 0;
    p.landKick = 0;
    RefillAmmo(p);
    G.savedPlayer = p;
    ResetRuntime();
    G.wave = 0;
    G.phase = WP_BREAK;
    G.phaseTimer = 6.0f;
    G.toSpawn = 0;
    G.bossSpawned = false;
    G.bossIndex = -1;
    G.stats = {};
    gLevelEndTimer = 0;
    gDeathTimer = 0;
    UpdateFlowField(G.level, p.pos);
    // se entra directo a jugar (sin pantalla previa), con un aviso breve del nivel
    G.state = GS_PLAY;
    ShowMessage(TextFormat("NIVEL %d", idx + 1), G.level.def->name, Color{240, 110, 60, 255}, 3.0f);
}

// =====================================================================
//  Progreso guardado (progreso.dat): cuantos niveles estan desbloqueados
//  y el inventario con el que se llego a cada nivel (punto de control).
//  Asi, elegir el nivel 3 te da exactamente lo que tenias al llegar a el.
// =====================================================================
struct Checkpoint { bool valid; int fichas; int grenades; WeaponState w[W_COUNT]; };
static int  gUnlocked = 1;                  // niveles disponibles (1..4)
static Checkpoint gCheck[NUM_LEVELS] = {};
static bool gPractice = false;              // modo PROBAR: no guarda ni desbloquea
static const char* PROGRESS_FILE = "progreso.dat";

static void SaveProgress() {
    FILE* f = fopen(PROGRESS_FILE, "w");
    if (!f) return;
    fprintf(f, "%d\n", gUnlocked);
    for (int i = 0; i < NUM_LEVELS; i++) {
        const Checkpoint& c = gCheck[i];
        fprintf(f, "%d %d %d", c.valid ? 1 : 0, c.fichas, c.grenades);
        for (int w = 0; w < W_COUNT; w++)
            fprintf(f, " %d %d %d %d %d", c.w[w].owned ? 1 : 0, c.w[w].up[0], c.w[w].up[1], c.w[w].up[2], c.w[w].up[3]);
        fprintf(f, "\n");
    }
    fclose(f);
}

static void LoadProgress() {
    gUnlocked = 1;
    for (auto& c : gCheck) c = Checkpoint();
    FILE* f = fopen(PROGRESS_FILE, "r");
    if (!f) return;
    if (fscanf(f, "%d", &gUnlocked) != 1) gUnlocked = 1;
    gUnlocked = (int)Clamp((float)gUnlocked, 1, NUM_LEVELS);
    for (int i = 0; i < NUM_LEVELS; i++) {
        Checkpoint& c = gCheck[i];
        int valid = 0;
        if (fscanf(f, "%d %d %d", &valid, &c.fichas, &c.grenades) != 3) break;
        c.valid = valid != 0;
        for (int w = 0; w < W_COUNT; w++) {
            int owned = 0;
            fscanf(f, "%d %d %d %d %d", &owned, &c.w[w].up[0], &c.w[w].up[1], &c.w[w].up[2], &c.w[w].up[3]);
            c.w[w].owned = owned != 0;
            for (int u = 0; u < UP_COUNT; u++) c.w[w].up[u] = (int)Clamp((float)c.w[w].up[u], 0, UP_MAX);
        }
    }
    fclose(f);
}

static void CaptureCheckpoint(int idx) {
    Checkpoint& c = gCheck[idx];
    c.valid = true;
    c.fichas = G.player.fichas;
    c.grenades = G.player.grenades;
    for (int w = 0; w < W_COUNT; w++) { c.w[w] = G.player.weapons[w]; c.w[w].mag = c.w[w].reserve = 0; }
    c.w[W_PISTOL].owned = true;
}

static void ApplyCheckpoint(int idx) {
    const Checkpoint& c = gCheck[idx];
    Player& p = G.player;
    p.fichas = c.fichas;
    p.grenades = c.grenades;
    for (int w = 0; w < W_COUNT; w++) {
        p.weapons[w].owned = c.w[w].owned || w == W_PISTOL;
        for (int u = 0; u < UP_COUNT; u++) p.weapons[w].up[u] = c.w[w].up[u];
    }
}

// practice = modo PROBAR: solo pistola y fichas iniciales, sin guardar nada
static void NewGame(int startLevel, bool practice) {
    InitPlayer(G.player, {0, 0, 0}, 0);
    gTotal = {};
    gPractice = practice;
    if (!practice && gCheck[startLevel].valid) ApplyCheckpoint(startLevel);
    StartLevel(startLevel);
    if (!practice) { CaptureCheckpoint(startLevel); SaveProgress(); }
}

// =====================================================================
//  Iluminacion del cuadro: se eligen las 8 luces mas relevantes
// =====================================================================
static void SetupLighting(const Camera3D& cam, bool flashlight) {
    const LevelDef* d = G.level.def;
    Vector3 sunDir = Vector3Normalize(d->sunDir);
    Vector3 sunC = ColV(d->sunColor, d->night ? 0.55f : 1.0f);
    Vector3 amb = ColV(d->ambient, 1.0f);
    Vector3 fog = ColV(d->fogColor);
    float density = d->fogDensity;
    SetShaderValue(A.lit, A.locViewPos, &cam.position, SHADER_UNIFORM_VEC3);
    SetShaderValue(A.lit, A.locSunDir, &sunDir, SHADER_UNIFORM_VEC3);
    SetShaderValue(A.lit, A.locSunColor, &sunC, SHADER_UNIFORM_VEC3);
    SetShaderValue(A.lit, A.locAmbient, &amb, SHADER_UNIFORM_VEC3);
    SetShaderValue(A.lit, A.locFogColor, &fog, SHADER_UNIFORM_VEC3);
    SetShaderValue(A.lit, A.locFogDensity, &density, SHADER_UNIFORM_FLOAT);
    int fl = flashlight ? 1 : 0;
    SetShaderValue(A.lit, A.locFlashOn, &fl, SHADER_UNIFORM_INT);
    if (flashlight) {
        Vector3 F = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
        Vector3 R = Vector3Normalize(Vector3CrossProduct(F, {0, 1, 0}));
        Vector3 fp = Vector3Add(cam.position, Vector3Add(Vector3Scale(R, 0.25f), {0, -0.25f, 0}));
        SetShaderValue(A.lit, A.locFlashPos, &fp, SHADER_UNIFORM_VEC3);
        SetShaderValue(A.lit, A.locFlashDir, &F, SHADER_UNIFORM_VEC3);
    }
    struct Cand { Vector3 pos, color; float radius, score; };
    std::vector<Cand> c;
    float t = (float)GetTime();
    for (auto& l : G.level.lights) {
        Vector3 pos = l.pos, col = l.color;
        if (l.flicker > 0) {
            float f = 1.0f - l.flicker * 0.35f * (0.5f + 0.5f * sinf(t * 13.0f + pos.x) * sinf(t * 7.3f + pos.z));
            col = Vector3Scale(col, f);
        } else if (l.flicker < 0) {   // baliza giratoria: posicion = centro + r·(cos ωt, 0, sin ωt)
            float w = 4.0f;
            pos = Vector3Add(pos, {cosf(w * t + pos.x) * 1.5f, 0, sinf(w * t + pos.x) * 1.5f});
        }
        c.push_back({pos, col, l.radius, Vector3Distance(pos, cam.position) - l.radius});
    }
    {   // luz amarilla de la caja de suministros
        Vector3 sp = Vector3Add(G.level.supplyPos, {0, 1.8f, 0});
        c.push_back({sp, ColV(Color{255, 210, 90, 255}, 0.6f), 5.0f, Vector3Distance(sp, cam.position) - 6.0f});
    }
    for (auto& l : G.tempLights)
        c.push_back({l.pos, l.color, l.radius, Vector3Distance(l.pos, cam.position) - l.radius - 30.0f});
    std::sort(c.begin(), c.end(), [](const Cand& a, const Cand& b) { return a.score < b.score; });
    int n = (int)fminf((float)c.size(), (float)MAX_LIGHTS);
    for (int i = 0; i < n; i++) {
        SetShaderValue(A.lit, A.locLightPos[i], &c[i].pos, SHADER_UNIFORM_VEC3);
        SetShaderValue(A.lit, A.locLightColor[i], &c[i].color, SHADER_UNIFORM_VEC3);
        SetShaderValue(A.lit, A.locLightRadius[i], &c[i].radius, SHADER_UNIFORM_FLOAT);
    }
    SetShaderValue(A.lit, A.locLightCount, &n, SHADER_UNIFORM_INT);
}

// =====================================================================
//  Escena 3D
// =====================================================================
static void DrawSkyObjects(const Camera3D& cam) {
    const LevelDef* d = G.level.def;
    if (G.level.hasCeiling) return;
    rlDisableDepthMask();
    if (!d->night) {
        Vector3 sp = Vector3Add(cam.position, Vector3Scale(Vector3Normalize(d->sunDir), -400));
        DrawSphere(sp, 30, ColorAlpha(Color{255, 190, 120, 255}, 0.25f));
        DrawSphere(sp, 18, Color{255, 226, 170, 255});
    } else {
        Vector3 mp = Vector3Add(cam.position, Vector3Scale(Vector3Normalize({-0.4f, 0.35f, 0.8f}), 400));
        DrawSphere(mp, 22, ColorAlpha(Color{200, 210, 255, 255}, 0.15f));
        DrawSphere(mp, 12, Color{235, 238, 255, 255});
        for (auto& s : gStars) DrawCube(Vector3Add(cam.position, s), 0.9f, 0.9f, 0.9f, Color{220, 225, 255, 200});
    }
    rlEnableDepthMask();
}

static void DrawScene(const Camera3D& cam, bool viewModel) {
    const LevelDef* d = G.level.def;
    ClearBackground(d->fogColor);
    int sw = ScreenW(), sh = ScreenH();
    if (!G.level.hasCeiling) {
        DrawRectangleGradientV(0, 0, sw, sh / 2, d->skyTop, d->skyBottom);
        DrawRectangle(0, sh / 2, sw, sh / 2, d->fogColor);
    }
    bool flash = d->flashlight;
    SetupLighting(cam, flash);
    BeginMode3D(cam);
    DrawSkyObjects(cam);
    DrawLevel(G.level, cam, G.realTime);
    DrawSupply(G.realTime);
    DrawEnemyShadows();
    DrawEnemies(cam);
    DrawProjectiles();
    DrawFx(cam);
    if (G.state == GS_PLAY) {
        DrawGrenadeArc();
        if (G.showPhysics) {
            DrawEnemyDebug();
            Vector3 b = {G.player.pos.x, 0.05f, G.player.pos.z};
            Vector3 v = Flat(G.player.vel);
            Vector3 fwd = Vector3Normalize(Flat(PlayerForward(G.player)));
            DrawLine3D(Vector3Add(b, Vector3Scale(fwd, 1.0f)), Vector3Add(Vector3Add(b, Vector3Scale(fwd, 1.0f)), v), MAGENTA);
        }
    }
    EndMode3D();
    if (viewModel) {
        rlDrawRenderBatchActive();
        glClear(GL_DEPTH_BUFFER_BIT);   // el arma nunca atraviesa paredes
        BeginMode3D(cam);
        DrawViewModel(cam, G.realTime);
        EndMode3D();
    }
}

// =====================================================================
//  Utilidades de UI
// =====================================================================
static float DrawWrapped(Font f, const char* text, Rectangle r, float size, Color c, float lineGap = 1.25f) {
    std::string s(text), line, word;
    float y = r.y;
    auto flush = [&](bool force) {
        if (!line.empty() || force) { DrawTextEx(f, line.c_str(), {r.x, y}, size, 1, c); y += size * lineGap; line.clear(); }
    };
    size_t i = 0;
    while (i <= s.size()) {
        if (i == s.size() || s[i] == ' ') {
            std::string test = line.empty() ? word : line + " " + word;
            if (MeasureTextEx(f, test.c_str(), size, 1).x > r.width && !line.empty()) { flush(false); line = word; }
            else line = test;
            word.clear();
        } else word += s[i];
        i++;
    }
    flush(false);
    return y - r.y;
}

static bool Button(const char* label, float cx, float y, float w, float h, int idx, float s) {
    Rectangle r = {cx - w / 2, y, w, h};
    bool hover = CheckCollisionPointRec(GetMousePosition(), r);
    if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) G.menuSel = idx;
    bool sel = G.menuSel == idx;
    DrawRectangleRec(r, sel ? Color{200, 90, 40, 220} : Color{20, 16, 14, 170});
    DrawRectangleLinesEx(r, 2, sel ? Color{255, 200, 140, 255} : Color{120, 100, 80, 160});
    DrawTextC(A.fontTitle, label, cx, y + h / 2 - 22 * s, 44 * s, sel ? WHITE : Color{230, 215, 195, 255}, 2);
    return (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) || (sel && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE)));
}

static void MenuNav(int count) {
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) G.menuSel = (G.menuSel + 1) % count;
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) G.menuSel = (G.menuSel + count - 1) % count;
}

static void DrawPanel(Rectangle r, Color c = Color{12, 10, 10, 215}) {
    DrawRectangleRec(r, c);
    DrawRectangleLinesEx(r, 2, Color{200, 140, 90, 200});
}

static void DrawCoin(float x, float y, float r) {
    DrawCircleV({x, y}, r, Color{150, 105, 30, 255});
    DrawCircleV({x, y}, r * 0.82f, Color{235, 185, 70, 255});
    DrawRing({x, y}, r * 0.45f, r * 0.58f, 0, 360, 24, Color{160, 110, 30, 255});
}

// =====================================================================
//  HUD
// =====================================================================
static void DrawCrosshair(float s) {
    Player& p = G.player;
    int cx = ScreenW() / 2, cy = ScreenH() / 2;
    const WeaponDef& w = WEAPONS[p.current];
    if (p.current == W_SNIPER && p.aimT > 0.85f) {
        // mira telescopica: anillo negro alrededor de un circulo
        float R = ScreenH() * 0.42f;
        DrawRing({(float)cx, (float)cy}, R, (float)ScreenW(), 0, 360, 64, BLACK);
        DrawRing({(float)cx, (float)cy}, R - 6, R, 0, 360, 64, Color{20, 20, 20, 255});
        DrawLine(cx - (int)R, cy, cx + (int)R, cy, ColorAlpha(BLACK, 0.85f));
        DrawLine(cx, cy - (int)R, cx, cy + (int)R, ColorAlpha(BLACK, 0.85f));
        DrawCircle(cx, cy, 2, RED);
        return;
    }
    if (p.aimT > 0.6f && p.current != W_SHOTGUN) { DrawCircle(cx, cy, 2, ColorAlpha(WHITE, 0.8f)); }
    else {
        float hs = Vector3Length(Flat(p.vel));
        float spread = w.spread * (1.0f - 0.8f * p.aimT) + hs * 0.004f + (p.onGround ? 0 : 0.04f) + p.spreadBonus;
        // ángulo -> pixeles: tan(spread) / tan(fov/2) * (alto/2)
        float gap = 6 + tanf(spread) / tanf(CurrentFov() * 0.5f * DEG2RAD) * ScreenH() * 0.5f;
        float len = 10 * s;
        Color c = ColorAlpha(WHITE, 0.9f);
        DrawRectangle(cx - (int)(gap + len), cy - 1, (int)len, 2, c);
        DrawRectangle(cx + (int)gap, cy - 1, (int)len, 2, c);
        DrawRectangle(cx - 1, cy - (int)(gap + len), 2, (int)len, c);
        DrawRectangle(cx - 1, cy + (int)gap, 2, (int)len, c);
        DrawRectangle(cx - 1, cy - 1, 2, 2, c);
    }
    if (p.hitMarker > 0) {
        Color c = p.hitMarkerHead ? Color{255, 80, 60, 255} : WHITE;
        float a = 8 * s, b = 16 * s;
        DrawLineEx({cx - b, cy - b}, {cx - a, cy - a}, 2.5f, c);
        DrawLineEx({cx + b, cy - b}, {cx + a, cy - a}, 2.5f, c);
        DrawLineEx({cx - b, cy + b}, {cx - a, cy + a}, 2.5f, c);
        DrawLineEx({cx + b, cy + b}, {cx + a, cy + a}, 2.5f, c);
    }
}

static void DrawPhysicsPanel(float s) {
    Player& p = G.player;
    Camera3D cam = GetPlayerCamera(p);
    float x = 16 * s, y = 110 * s, w = 430 * s, lh = 22 * s;
    DrawPanel({x, y, w, 16 * lh + 20 * s}, Color{6, 10, 16, 210});
    float ty = y + 10 * s;
    auto L = [&](const char* t, Color c = Color{210, 230, 255, 255}) { DrawTextL(A.fontBody, t, x + 12 * s, ty, 19 * s, c); ty += lh; };
    L("PANEL DE FISICA  (F1)", Color{120, 220, 255, 255});
    L(TextFormat("Posicion  P = (%.1f, %.1f, %.1f) m", p.pos.x, p.pos.y, p.pos.z));
    L(TextFormat("Velocidad v = (%.2f, %.2f, %.2f)  |v| = %.2f m/s", p.vel.x, p.vel.y, p.vel.z, Vector3Length(p.vel)));
    L(TextFormat("Gravedad g = %.2f m/s²   en suelo: %s", GRAVITY, p.onGround ? "si" : "no"));
    L(TextFormat("Camara: yaw %.0f°  pitch %.0f°  FOV %.0f°", fmodf(p.yaw * RAD2DEG + 3600, 360), p.pitch * RAD2DEG, CurrentFov()));
    float aspect = (float)ScreenW() / ScreenH();
    L(TextFormat("Perspectiva: aspecto %.2f   f = 1/tan(FOV/2) = %.2f", aspect, 1.0f / tanf(CurrentFov() * 0.5f * DEG2RAD)));
    L(TextFormat("Retroceso (resorte): θ = %.3f rad  ω = %.2f rad/s", p.recoilAngle, p.recoilVel));
    L(TextFormat("Ultimo impulso |J| = %.1f N·s   Δv = J/m = %.2f m/s", G.lastImpulse, Vector3Length(G.lastImpulseVec)));
    L(TextFormat("Caida (barra rigida): ω0 = %.2f rad/s", G.lastFallOmega));
    L(TextFormat("Pruebas de colision este cuadro: %d", G.collisionTests));
    L(TextFormat("Enemigos activos: %d   proyectiles: %d", AliveEnemies(), (int)G.projectiles.size()));
    L(TextFormat("Particulas: %d   luces dinamicas: %d", (int)G.particles.size(), (int)G.tempLights.size()));
    L("Verde = caja (cuerpo)   Amarillo = esfera (cabeza)", Color{170, 230, 170, 255});
    L("Celeste = velocidad v   Naranja = direccion al jugador", Color{170, 230, 170, 255});
    L("Magenta = tu vector velocidad   G = trayectoria granada", Color{170, 230, 170, 255});
    (void)cam;
}

static void DrawHUD() {
    Player& p = G.player;
    int sw = ScreenW(), sh = ScreenH();
    float s = UiScale();
    Rectangle full = {0, 0, (float)sw, (float)sh};
    Rectangle vsrc = {0, 0, (float)A.texVignette.width, (float)A.texVignette.height};
    DrawTexturePro(A.texVignette, vsrc, full, {0, 0}, 0, ColorAlpha(BLACK, G.level.def->night ? 0.75f : 0.55f));
    float danger = fmaxf(p.hurtFlash * 0.8f, p.health < 35 ? (0.35f + 0.2f * sinf(G.realTime * 6)) * (1 - p.health / 35.0f) : 0.0f);
    if (danger > 0.01f) DrawTexturePro(A.texVignette, vsrc, full, {0, 0}, 0, ColorAlpha(Color{200, 0, 0, 255}, Clamp(danger, 0, 1)));

    DrawFloatTexts(GetPlayerCamera(p));
    if (p.alive) DrawCrosshair(s);

    // indicador de direccion del dano: angulo del atacante en el sistema local de la camara
    if (p.hurtDirTimer > 0 && p.alive) {
        Vector3 to = Flat(Vector3Subtract(p.lastHurtFrom, p.pos));
        Vector3 F = Vector3Normalize(Flat(PlayerForward(p)));
        Vector3 R = {-F.z, 0, F.x};   // vector derecho (perpendicular a F en el plano XZ)
        float ang = atan2f(Vector3DotProduct(to, R), Vector3DotProduct(to, F));
        float a = fminf(1.0f, p.hurtDirTimer);
        Vector2 c = {sw / 2.0f, sh / 2.0f};
        float rad = 150 * s;
        float deg = ang * RAD2DEG - 90;
        DrawRing(c, rad, rad + 10 * s, deg - 22, deg + 22, 20, ColorAlpha(Color{230, 30, 20, 255}, 0.75f * a));
    }

    // ---- salud y fichas (abajo izquierda) ----
    float x = 24 * s, y = sh - 112 * s;
    DrawPanel({x - 8 * s, y - 8 * s, 330 * s, 100 * s}, Color{10, 8, 8, 170});
    DrawTextL(A.fontTitle, "SALUD", x, y, 26 * s, Color{220, 200, 180, 255}, 2);
    float hp = p.health / p.maxHealth;
    Color hc = hp > 0.5f ? Color{120, 220, 110, 255} : hp > 0.25f ? Color{240, 190, 60, 255} : Color{240, 60, 50, 255};
    DrawRectangle((int)x, (int)(y + 30 * s), (int)(300 * s), (int)(16 * s), Color{40, 30, 30, 220});
    DrawRectangle((int)x, (int)(y + 30 * s), (int)(300 * s * hp), (int)(16 * s), hc);
    DrawTextR(A.fontBody, TextFormat("%d", (int)ceilf(p.health)), x + 300 * s, y + 2 * s, 22 * s, WHITE);
    DrawCoin(x + 14 * s, y + 70 * s, 13 * s);
    DrawTextL(A.fontTitle, FormatInt(p.fichas).c_str(), x + 34 * s, y + 52 * s, 38 * s, Color{255, 215, 110, 255}, 2);
    DrawTextL(A.fontBody, "fichas", x + 34 * s + MeasureTextEx(A.fontTitle, FormatInt(p.fichas).c_str(), 38 * s, 2).x + 8 * s, y + 62 * s, 20 * s, Color{220, 190, 120, 255});

    // ---- arma (abajo derecha) ----
    const WeaponState& ws = p.weapons[p.current];
    float rx = sw - 24 * s;
    DrawPanel({rx - 330 * s, y - 8 * s, 338 * s, 100 * s}, Color{10, 8, 8, 170});
    std::string wname = WEAPONS[p.current].name;
    DrawTextR(A.fontTitle, wname.c_str(), rx, y, 28 * s, Color{220, 200, 180, 255}, 2);
    int ups = UpgradeTotal(ws);
    if (ups > 0) DrawTextR(A.fontBody, TextFormat("+%d mejoras", ups), rx - MeasureTextEx(A.fontTitle, wname.c_str(), 28 * s, 2).x - 12 * s, y + 4 * s, 18 * s, Color{255, 190, 90, 255});
    Color mc = ws.mag == 0 ? Color{255, 80, 60, 255} : WHITE;
    std::string res = "/ " + std::to_string(ws.reserve);
    float resW = MeasureTextEx(A.fontTitle, res.c_str(), 30 * s, 1).x;
    DrawTextR(A.fontTitle, res.c_str(), rx, y + 46 * s, 30 * s, Color{190, 180, 170, 255});
    DrawTextR(A.fontTitle, std::to_string(ws.mag).c_str(), rx - resW - 8 * s, y + 30 * s, 52 * s, mc, 1);
    // granadas
    for (int i = 0; i < 4; i++) {
        Color gc = i < p.grenades ? Color{120, 170, 90, 255} : Color{60, 60, 60, 160};
        DrawCircle((int)(rx - 310 * s + i * 22 * s), (int)(y + 70 * s), 8 * s, gc);
    }
    DrawTextL(A.fontBody, "[G]", rx - 222 * s, y + 59 * s, 18 * s, Color{180, 170, 160, 255});
    if (p.reloadTimer > 0) {
        float k = 1.0f - p.reloadTimer / EffectiveReload(p.current, ws);
        DrawRectangle(sw / 2 - (int)(80 * s), sh / 2 + (int)(40 * s), (int)(160 * s), (int)(6 * s), Color{30, 30, 30, 200});
        DrawRectangle(sw / 2 - (int)(80 * s), sh / 2 + (int)(40 * s), (int)(160 * s * k), (int)(6 * s), Color{255, 220, 150, 255});
        DrawTextC(A.fontBody, "RECARGANDO", sw / 2.0f, sh / 2 + 50 * s, 18 * s, Color{255, 230, 190, 255});
    } else if (ws.mag <= EffectiveMag(p.current, ws) / 4 && p.alive) {
        DrawTextC(A.fontBody, ws.reserve > 0 ? "RECARGA  [R]" : "SIN MUNICION", sw / 2.0f, sh / 2 + 44 * s, 20 * s, Color{255, 120, 90, 230});
    }
    // ranuras de armas
    for (int i = 0; i < W_COUNT; i++) {
        if (!p.weapons[i].owned) continue;
        float bx = rx - 330 * s + i * 82 * s, by = y - 40 * s;
        bool cur = i == p.current;
        DrawRectangle((int)bx, (int)by, (int)(76 * s), (int)(26 * s), cur ? Color{200, 90, 40, 200} : Color{20, 16, 14, 150});
        DrawTextC(A.fontBody, TextFormat("%d %s", i + 1, i == W_SNIPER ? "FUSIL" : WEAPONS[i].name), bx + 38 * s, by + 3 * s, 17 * s, WHITE);
    }

    // ---- oleada (arriba centro) ----
    const LevelDef* d = G.level.def;
    DrawTextC(A.fontBody, d->name, sw / 2.0f, 10 * s, 20 * s, Color{220, 200, 180, 220});
    if (G.wave > 0) DrawTextC(A.fontTitle, TextFormat("OLEADA  %d / %d", G.wave, d->waves), sw / 2.0f, 30 * s, 46 * s, Color{235, 80, 50, 255}, 3);
    if (G.phase == WP_BREAK && gLevelEndTimer <= 0) {
        DrawTextC(A.fontBody, TextFormat("Siguiente oleada en %d   ·   [N] empezar ya", (int)ceilf(G.phaseTimer)), sw / 2.0f, 80 * s, 22 * s, Color{240, 230, 210, 255});
    } else if (G.phase == WP_ACTIVE) {
        DrawTextC(A.fontBody, TextFormat("Mutantes restantes: %d", G.toSpawn + AliveEnemies()), sw / 2.0f, 80 * s, 20 * s, Color{240, 220, 200, 220});
    }
    // barra del jefe
    if (G.bossIndex >= 0 && G.bossIndex < (int)G.enemies.size()) {
        Enemy& b = G.enemies[G.bossIndex];
        if (b.type == E_BOSS && b.state != EN_DEAD && b.state != EN_DYING) {
            float bw = 600 * s, bx = sw / 2 - bw / 2, by = 112 * s;
            DrawTextC(A.fontTitle, "EL CAPATAZ", sw / 2.0f, by - 4 * s, 30 * s, Color{255, 120, 100, 255}, 3);
            DrawRectangle((int)bx, (int)(by + 28 * s), (int)bw, (int)(14 * s), Color{30, 10, 10, 220});
            DrawRectangle((int)bx, (int)(by + 28 * s), (int)(bw * b.hp / b.maxHp), (int)(14 * s), Color{200, 30, 30, 255});
            DrawRectangleLines((int)bx, (int)(by + 28 * s), (int)bw, (int)(14 * s), Color{255, 160, 120, 200});
        }
    }
    // caja de suministros: etiqueta flotante y opciones de compra
    {
        Camera3D cam = GetPlayerCamera(p);
        Vector3 lp = Vector3Add(G.level.supplyPos, {0, 2.4f, 0});
        float dl = Vector3Distance(lp, cam.position);
        if (dl < 22 && Vector3DotProduct(Vector3Subtract(lp, cam.position), Vector3Subtract(cam.target, cam.position)) > 0) {
            Vector2 sp = GetWorldToScreen(lp, cam);
            DrawTextC(A.fontTitle, "SUMINISTROS", sp.x, sp.y, 26 * s, ColorAlpha(Color{255, 215, 110, 255}, Clamp(1.4f - dl / 22, 0, 1)), 2);
        }
    }
    if (!gPrompt.empty()) {
        float pw = MeasureTextEx(A.fontBody, gPrompt.c_str(), 24 * s, 1).x + 40 * s;
        DrawRectangle((int)(sw / 2 - pw / 2), (int)(sh * 0.72f), (int)pw, (int)(40 * s), Color{10, 8, 8, 200});
        DrawTextC(A.fontBody, gPrompt.c_str(), sw / 2.0f, sh * 0.72f + 8 * s, 24 * s, Color{255, 230, 170, 255});
    }
    // recordatorio de la tienda
    if (G.phase == WP_BREAK && gLevelEndTimer <= 0 && p.alive) {
        float a = 0.7f + 0.3f * sinf(G.realTime * 4);
        DrawTextC(A.fontTitle, "[TAB]  TIENDA  ·  ARMAS Y MEJORAS", sw / 2.0f, sh * 0.66f, 30 * s, ColorAlpha(Color{255, 215, 120, 255}, a), 2);
    }
    // mensajes grandes
    if (G.msg.life > 0) {
        float a = fminf(1.0f, G.msg.life / 0.5f) * fminf(1.0f, (G.msg.maxLife - G.msg.life) / 0.25f + 0.2f);
        if (!G.msg.big.empty()) {
            DrawTextC(A.fontTitle, G.msg.big.c_str(), sw / 2.0f + 3, sh * 0.26f + 3, 84 * s, ColorAlpha(BLACK, 0.6f * a), 4);
            DrawTextC(A.fontTitle, G.msg.big.c_str(), sw / 2.0f, sh * 0.26f, 84 * s, ColorAlpha(G.msg.c, a), 4);
        }
        DrawTextC(A.fontBody, G.msg.small.c_str(), sw / 2.0f, sh * 0.26f + (G.msg.big.empty() ? 0 : 84 * s), 26 * s, ColorAlpha(WHITE, a));
    }
    if (G.showPhysics) DrawPhysicsPanel(s);
    if (gPractice && gTestFrames < 0) DrawTextL(A.fontTitle, "MODO PRUEBA", 16 * s, 10 * s, 28 * s, ColorAlpha(Color{120, 190, 255, 255}, 0.85f), 2);
}

// =====================================================================
//  Pantallas
// =====================================================================
static void DrawDim(float a) { DrawRectangle(0, 0, ScreenW(), ScreenH(), ColorAlpha(BLACK, a)); }

// ---------------------------------------------------------------------
//  LOGO: una ficha salitrera (moneda de la oficina) con una gran Z
//  marcada por tres zarpazos. Dibujado con figuras (sin imagenes).
// ---------------------------------------------------------------------
static void DrawLetterOnArc(int cp, Vector2 p, float rotDeg, float size, Color col) {
    // dibuja un caracter centrado en p y rotado
    int idx = GetGlyphIndex(A.fontTitle, cp);
    float scale = size / A.fontTitle.baseSize;
    Rectangle src = A.fontTitle.recs[idx];
    Rectangle dst = {p.x, p.y, src.width * scale, src.height * scale};
    Vector2 org = {dst.width / 2, dst.height / 2};
    DrawTexturePro(A.fontTitle.texture, src, dst, org, rotDeg, col);
}

static void DrawArcText(const char* text, Vector2 c, float radius, float size, float midAngle, bool top, Color col) {
    int n = 0, cps[64];
    for (const char* p = text; *p && n < 64;) { int bytes = 0; cps[n++] = GetCodepointNext(p, &bytes); p += bytes; }
    float step = size * 0.55f / radius;
    for (int i = 0; i < n; i++) {
        float k = i - (n - 1) / 2.0f;
        float a = top ? midAngle + step * k : midAngle - step * k;
        Vector2 p = {c.x + cosf(a) * radius, c.y + sinf(a) * radius};
        DrawLetterOnArc(cps[i], p, a * RAD2DEG + (top ? 90.0f : -90.0f), size, col);
    }
}

// t: progreso de la animacion de los zarpazos (0..1). alpha: transparencia general
static void DrawLogo(Vector2 c, float R, float slash, float alpha) {
    Color copper = ColorAlpha(Color{168, 92, 42, 255}, alpha);
    Color copperD = ColorAlpha(Color{110, 56, 26, 255}, alpha);
    Color copperL = ColorAlpha(Color{214, 140, 78, 255}, alpha);
    Color bone = ColorAlpha(Color{240, 226, 196, 255}, alpha);
    Color ink = ColorAlpha(Color{28, 14, 10, 255}, alpha);
    Color blood = ColorAlpha(Color{170, 22, 16, 255}, alpha);
    // brillo detras
    DrawCircleGradient((int)c.x, (int)c.y, R * 1.7f, ColorAlpha(Color{200, 80, 30, 255}, 0.35f * alpha), ColorAlpha(BLACK, 0));
    // canto dentado de la ficha
    for (int i = 0; i < 48; i++) {
        float a = i * 2 * PI / 48;
        DrawCircleV({c.x + cosf(a) * R * 0.985f, c.y + sinf(a) * R * 0.985f}, R * 0.055f, copperD);
    }
    DrawCircleV(c, R, copperD);
    DrawCircleV(c, R * 0.95f, copper);
    DrawRing(c, R * 0.70f, R * 0.74f, 0, 360, 64, copperD);
    for (int i = 0; i < 40; i++) {   // perlado de la moneda
        float a = i * 2 * PI / 40;
        DrawCircleV({c.x + cosf(a) * R * 0.66f, c.y + sinf(a) * R * 0.66f}, R * 0.012f, copperL);
    }
    // textos en el borde, como las fichas reales
    DrawArcText("OFICINA ZONA Z", c, R * 0.84f, R * 0.17f, -PI / 2, true, ColorAlpha(Color{250, 214, 160, 255}, alpha));
    DrawArcText("TARAPACÁ", c, R * 0.84f, R * 0.17f, PI / 2, false, ColorAlpha(Color{250, 214, 160, 255}, alpha));
    DrawCircleV({c.x - R * 0.84f, c.y}, R * 0.03f, copperL);
    DrawCircleV({c.x + R * 0.84f, c.y}, R * 0.03f, copperL);
    // la Z: barra superior, diagonal y barra inferior (con sombra)
    float w = R * 0.86f, h = R * 0.86f, th = R * 0.17f;
    for (int pass = 0; pass < 2; pass++) {
        Vector2 o = pass == 0 ? Vector2{R * 0.04f, R * 0.05f} : Vector2{0, 0};
        Color col = pass == 0 ? ink : bone;
        float x0 = c.x - w / 2 + o.x, x1 = c.x + w / 2 + o.x, y0 = c.y - h / 2 + o.y, y1 = c.y + h / 2 + o.y;
        DrawRectangleRec({x0, y0, w, th}, col);
        DrawRectangleRec({x0, y1 - th, w, th}, col);
        Vector2 a = {x1 - th * 1.25f, y0 + th}, b = {x1, y0 + th}, d = {x0, y1 - th}, e = {x0 + th * 1.25f, y1 - th};
        DrawTriangle(a, d, e, col);
        DrawTriangle(a, e, b, col);
    }
    // tres zarpazos que cruzan la ficha (aparecen con la animacion)
    for (int k = 0; k < 3; k++) {
        float off = (k - 1) * R * 0.22f;
        Vector2 p0 = {c.x - R * 0.62f + off, c.y - R * 0.55f};
        Vector2 p1 = {c.x + R * 0.38f + off, c.y + R * 0.62f};
        float prog = Clamp(slash * 3.0f - k * 0.6f, 0.0f, 1.0f);
        if (prog <= 0) continue;
        Vector2 pe = Vector2Lerp(p0, p1, prog);
        Vector2 dir = Vector2Normalize(Vector2Subtract(p1, p0));
        Vector2 nrm = {-dir.y, dir.x};
        float wid = R * 0.05f;
        Vector2 mid = Vector2Lerp(p0, pe, 0.5f);
        // trazo ahusado: fino en los extremos, grueso al centro
        DrawTriangle(p0, Vector2Add(mid, Vector2Scale(nrm, wid)), Vector2Subtract(mid, Vector2Scale(nrm, wid)), blood);
        DrawTriangle(pe, Vector2Subtract(mid, Vector2Scale(nrm, wid)), Vector2Add(mid, Vector2Scale(nrm, wid)), blood);
        DrawTriangle(p0, Vector2Subtract(mid, Vector2Scale(nrm, wid)), Vector2Add(mid, Vector2Scale(nrm, wid)), blood);
        DrawTriangle(pe, Vector2Add(mid, Vector2Scale(nrm, wid)), Vector2Subtract(mid, Vector2Scale(nrm, wid)), blood);
    }
}

static void DrawTitleBlock(float s, float y) {
    int sw = ScreenW();
    float R = 78 * s;
    float lx = sw / 2.0f - 215 * s;
    DrawLogo({lx, y + 82 * s}, R, 1.0f, 1.0f);
    float tx = lx + R + 26 * s;
    DrawTextL(A.fontTitle, GAME_NAME_MAIN, tx + 5 * s, y + 5 * s, 140 * s, ColorAlpha(BLACK, 0.7f), 6);
    DrawTextL(A.fontTitle, GAME_NAME_MAIN, tx, y, 140 * s, Color{240, 110, 60, 255}, 6);
    DrawTextL(A.fontTitle, GAME_NAME_SUB, tx + 4 * s, y + 124 * s, 52 * s, Color{250, 225, 190, 255}, 14);
    DrawTextC(A.fontBody, GAME_SUBTITLE, sw / 2.0f, y + 196 * s, 22 * s, ColorAlpha(Color{250, 225, 190, 255}, 0.85f), 2);
}

// ---------------------------------------------------------------------
//  PANTALLA DE INICIO: creditos -> logo animado -> "presiona una tecla"
// ---------------------------------------------------------------------
static float gSplashT = 0;
static bool  gSplashImpact = false, gSplashSlash = false;
static float gMenuFade = 0;   // fundido de entrada al menu

static void UpdateDrawSplash(float s, float dt) {
    int sw = ScreenW(), sh = ScreenH();
    gSplashT += dt;
    float t = gSplashT;
    const float CRED = 2.8f;   // duracion de los creditos
    bool anyKey = GetKeyPressed() != 0 || IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    ClearBackground(BLACK);

    if (t < CRED) {   // ---- creditos ----
        float a = fminf(Clamp(t / 0.6f, 0, 1), Clamp((CRED - t) / 0.6f, 0, 1));
        DrawTextC(A.fontBody, "UNIVERSIDAD DE TARAPACÁ", sw / 2.0f, sh * 0.42f, 30 * s, ColorAlpha(Color{230, 215, 195, 255}, a), 6);
        DrawTextC(A.fontBody, "Fundamentos Teóricos de Video Juegos  ·  presenta", sw / 2.0f, sh * 0.42f + 44 * s, 20 * s, ColorAlpha(Color{170, 160, 150, 255}, a), 2);
        if (anyKey) gSplashT = CRED;
        return;
    }
    float u = t - CRED;   // tiempo dentro de la pantalla del logo
    // fondo: degradado oscuro con brillo rojizo de horizonte
    DrawRectangleGradientV(0, 0, sw, sh, Color{8, 6, 8, 255}, Color{52, 20, 12, 255});
    DrawCircleGradient(sw / 2, (int)(sh * 1.05f), sh * 0.9f, ColorAlpha(Color{180, 70, 30, 255}, 0.35f), ColorAlpha(BLACK, 0));
    // polvo de la pampa a la deriva (posiciones pseudoaleatorias fijas + tiempo)
    for (int i = 0; i < 90; i++) {
        float fx = fmodf(i * 97.31f + u * (12 + (i % 7) * 6), (float)sw + 40) - 20;
        float fy = fmodf(i * 53.17f + sinf(u * 0.7f + i) * 20 + i * 11.0f, (float)sh);
        DrawCircleV({fx, fy}, (1.0f + (i % 3)) * s, ColorAlpha(Color{230, 170, 120, 255}, 0.08f + 0.06f * (i % 4)));
    }
    // logo: cae desde arriba con escala y "golpe" (sacudida) al aterrizar
    float k = Clamp(u / 0.7f, 0, 1);
    float ease = 1 - powf(1 - k, 3);
    if (k >= 1 && !gSplashImpact) { gSplashImpact = true; PlaySfx1(A.sKill, 0.9f, 0.55f); PlaySfx1(A.sRockImpact[0], 0.6f, 0.7f); }
    float shake = gSplashImpact ? fmaxf(0, 1 - (u - 0.7f) / 0.4f) * 8 * s : 0;
    Vector2 c = {sw / 2.0f + Frand(-1, 1) * shake, sh * 0.36f + Frand(-1, 1) * shake};
    float R = (130 + 60 * (1 - ease)) * s;
    float slash = Clamp((u - 1.0f) / 0.5f, 0, 1);
    if (u > 1.0f && !gSplashSlash) { gSplashSlash = true; PlaySfx1(A.sThrow, 0.9f, 1.4f); PlaySfx1(A.sGroan[1], 0.7f, 0.9f); }
    DrawLogo(c, R, slash, ease);
    // titulo
    float ta = Clamp((u - 1.3f) / 0.6f, 0, 1);
    float ty = sh * 0.36f + 150 * s + (1 - ta) * 20 * s;
    DrawTextC(A.fontTitle, GAME_NAME_MAIN, sw / 2.0f + 5 * s, ty + 5 * s, 150 * s, ColorAlpha(BLACK, 0.7f * ta), 10);
    DrawTextC(A.fontTitle, GAME_NAME_MAIN, sw / 2.0f, ty, 150 * s, ColorAlpha(Color{240, 110, 60, 255}, ta), 10);
    float sa = Clamp((u - 1.8f) / 0.6f, 0, 1);
    DrawTextC(A.fontTitle, GAME_NAME_SUB, sw / 2.0f, ty + 132 * s, 54 * s, ColorAlpha(Color{250, 225, 190, 255}, sa), 22);
    // invitacion a continuar
    if (u > 2.6f) {
        float blink = 0.45f + 0.55f * (0.5f + 0.5f * sinf((u - 2.6f) * 4));
        DrawTextC(A.fontBody, "PRESIONA CUALQUIER TECLA PARA COMENZAR", sw / 2.0f, sh - 70 * s, 24 * s, ColorAlpha(WHITE, blink), 4);
    }
    DrawTextC(A.fontBody, GAME_SUBTITLE, sw / 2.0f, sh - 34 * s, 16 * s, ColorAlpha(Color{170, 150, 130, 255}, sa * 0.8f), 2);
    DrawTexturePro(A.texVignette, {0, 0, (float)A.texVignette.width, (float)A.texVignette.height}, {0, 0, (float)sw, (float)sh}, {0, 0}, 0, ColorAlpha(BLACK, 0.7f));
    if (anyKey) {
        if (u < 2.6f) gSplashT = CRED + 2.6f;   // primera tecla: completa la animacion
        else { G.state = GS_MENU; G.menuSel = 0; gMenuFade = 1.0f; PlaySfx1(A.sBuy, 0.35f); }
    }
}

// Icono de la ventana generado a partir del logo
static void SetLogoIcon() {
    RenderTexture2D rt = LoadRenderTexture(128, 128);
    BeginTextureMode(rt);
    ClearBackground(BLANK);
    DrawLogo({64, 64}, 58, 1.0f, 1.0f);
    EndTextureMode();
    Image img = LoadImageFromTexture(rt.texture);
    ImageFlipVertical(&img);
    SetWindowIcon(img);
    UnloadImage(img);
    UnloadRenderTexture(rt);
}

static void UpdateDrawMenu(float s) {
    int sw = ScreenW(), sh = ScreenH();
    DrawDim(0.35f);
    DrawRectangleGradientV(0, sh / 2, sw, sh / 2, ColorAlpha(BLACK, 0), ColorAlpha(BLACK, 0.7f));
    DrawTitleBlock(s, sh * 0.10f);
    const char* items[] = {"JUGAR", "SELECCIONAR NIVEL", "COMO JUGAR", "CONFIGURACION", "SALIR"};
    MenuNav(5);
    float y0 = sh * 0.44f;
    for (int i = 0; i < 5; i++) {
        if (Button(items[i], sw / 2.0f, y0 + i * 66 * s, 420 * s, 54 * s, i, s)) {
            PlaySfx1(A.sBuy, 0.3f);
            if (i == 0) NewGame(0, false);
            else if (i == 1) { G.state = GS_LEVEL_SELECT; G.menuSel = 0; }
            else if (i == 2) G.state = GS_HELP;
            else if (i == 3) OpenSettings(GS_MENU);
            else G.quit = true;
            break;
        }
    }
    DrawTextC(A.fontBody, "Proyecto Semestral · Fundamentos Teoricos de Video Juegos · raylib", sw / 2.0f, sh - 34 * s, 18 * s, ColorAlpha(WHITE, 0.6f));
}

static void UpdateDrawLevelSelect(float s) {
    int sw = ScreenW(), sh = ScreenH();
    DrawDim(0.6f);
    DrawTextC(A.fontTitle, "SELECCIONAR NIVEL", sw / 2.0f, sh * 0.08f, 80 * s, Color{240, 110, 60, 255}, 4);
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) G.menuSel = (G.menuSel + 1) % NUM_LEVELS;
    if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) G.menuSel = (G.menuSel + NUM_LEVELS - 1) % NUM_LEVELS;
    float cw = 270 * s, ch = 330 * s, gap = 24 * s;
    float x0 = sw / 2.0f - (NUM_LEVELS * cw + (NUM_LEVELS - 1) * gap) / 2;
    for (int i = 0; i < NUM_LEVELS; i++) {
        Rectangle r = {x0 + i * (cw + gap), sh * 0.24f, cw, ch};
        bool locked = i >= gUnlocked;
        bool hover = CheckCollisionPointRec(GetMousePosition(), r);
        if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) G.menuSel = i;
        bool sel = G.menuSel == i;
        const LevelDef& d = LEVEL_DEFS[i];
        DrawRectangleGradientV((int)r.x, (int)r.y, (int)r.width, (int)r.height, d.skyBottom, d.skyTop);
        DrawRectangleRec(r, ColorAlpha(BLACK, sel ? 0.2f : 0.5f));
        DrawTextC(A.fontTitle, TextFormat("NIVEL %d", i + 1), r.x + cw / 2, r.y + 18 * s, 54 * s, WHITE, 3);
        DrawWrapped(A.fontTitle, d.name, {r.x + 16 * s, r.y + 84 * s, cw - 32 * s, 100}, 34 * s, Color{255, 210, 160, 255}, 1.0f);
        if (!locked) DrawWrapped(A.fontBody, d.subtitle, {r.x + 16 * s, r.y + 180 * s, cw - 32 * s, 80}, 20 * s, Color{220, 210, 200, 255});
        DrawTextL(A.fontBody, TextFormat("%d oleadas%s", d.waves, d.boss ? " + jefe final" : ""), r.x + 16 * s, r.y + ch - 40 * s, 20 * s, Color{240, 220, 200, 255});
        if (locked) {
            // candado: arco + cuerpo
            DrawRectangleRec(r, ColorAlpha(BLACK, 0.68f));
            Vector2 lc = {r.x + cw / 2, r.y + ch * 0.47f};
            DrawRing({lc.x, lc.y - 16 * s}, 16 * s, 23 * s, 180, 360, 24, Color{200, 190, 180, 255});
            DrawRectangleRounded({lc.x - 30 * s, lc.y - 16 * s, 60 * s, 46 * s}, 0.2f, 6, Color{200, 190, 180, 255});
            DrawCircleV({lc.x, lc.y + 4 * s}, 6 * s, Color{40, 32, 28, 255});
            DrawTextC(A.fontBody, TextFormat("Completa el nivel %d", i), lc.x, lc.y + 44 * s, 20 * s, Color{230, 215, 195, 255});
        } else if (gCheck[i].valid && i > 0) {
            int nw = 0;
            for (int w = 0; w < W_COUNT; w++) if (gCheck[i].w[w].owned || w == W_PISTOL) nw++;
            DrawTextL(A.fontBody, TextFormat("Empiezas con %d arma%s y %s fichas", nw, nw > 1 ? "s" : "", FormatInt(gCheck[i].fichas).c_str()), r.x + 16 * s, r.y + ch - 68 * s, 16 * s, Color{140, 230, 150, 255});
        }
        DrawRectangleLinesEx(r, sel ? 4.0f : 2.0f, sel ? Color{255, 200, 140, 255} : Color{120, 100, 80, 200});
        if ((hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) || (sel && IsKeyPressed(KEY_ENTER))) {
            if (locked) { PlaySfx1(A.sDeny, 0.4f); }
            else { PlaySfx1(A.sBuy, 0.3f); NewGame(i, false); return; }
        }
        // PROBAR: cualquier nivel, con la pistola inicial, sin guardar progreso
        if (ShopButton({r.x + 30 * s, r.y + ch + 14 * s, cw - 60 * s, 42 * s}, "PROBAR NIVEL", true, s, Color{70, 110, 150, 255})) {
            PlaySfx1(A.sBuy, 0.3f);
            NewGame(i, true);
            return;
        }
    }
    DrawTextC(A.fontBody, "Completa un nivel para desbloquear el siguiente  ·  PROBAR NIVEL: juega cualquiera con la pistola inicial, sin guardar",
              sw / 2.0f, sh * 0.24f + ch + 74 * s, 18 * s, ColorAlpha(WHITE, 0.75f));
    // reiniciar progreso (pide confirmacion con un segundo clic)
    static float confirmT = 0;
    confirmT -= GetFrameTime();
    if (ShopButton({sw / 2.0f - 170 * s, sh - 70 * s, 340 * s, 42 * s}, confirmT > 0 ? "¿SEGURO? CLIC OTRA VEZ" : "REINICIAR PROGRESO", true, s, Color{150, 50, 40, 255})) {
        if (confirmT > 0) {
            gUnlocked = 1;
            for (auto& c : gCheck) c = Checkpoint();
            SaveProgress();
            PlaySfx1(A.sDeny, 0.4f);
            confirmT = 0;
        } else confirmT = 3.0f;
    }
    if (IsKeyPressed(KEY_ESCAPE)) { G.state = GS_MENU; G.menuSel = 1; }
}

// Lista de controles (la usan "Como jugar" y la pantalla CONTROLES de la pausa)
static const char* CONTROL_KEYS[] = {"W A S D", "Ratón", "Clic izquierdo", "Clic derecho", "R", "1 2 3 4 / rueda", "Mantener G",
                                     "Espacio", "Shift", "Ctrl (mantener) / C", "E", "F", "TAB", "N", "F1", "ESC", "F11"};
static const char* CONTROL_ACTIONS[] = {"Moverse", "Mirar", "Disparar", "Apuntar", "Recargar", "Cambiar de arma",
                                        "Granada (soltar para lanzar)", "Saltar", "Correr", "Agacharse",
                                        "Munición (en la caja de suministros)", "Botiquín (en la caja de suministros)",
                                        "Tienda: armas, granadas y mejoras", "Iniciar la oleada ya", "Panel de física",
                                        "Pausa", "Pantalla completa"};
constexpr int CONTROL_COUNT = 17;

static void DrawControlsList(float x, float y, float keyW, float lh, float s, int from, int to) {
    for (int i = from; i < to; i++) {
        float yy = y + (i - from) * lh;
        DrawTextL(A.fontBody, CONTROL_KEYS[i], x, yy, 22 * s, Color{255, 200, 140, 255});
        DrawTextL(A.fontBody, CONTROL_ACTIONS[i], x + keyW, yy, 22 * s, WHITE);
    }
}

static void UpdateDrawControls(float s) {
    int sw = ScreenW(), sh = ScreenH();
    DrawDim(0.75f);
    float W = 1000 * s, H = 600 * s;
    Rectangle panel = {sw / 2 - W / 2, sh / 2 - H / 2, W, H};
    DrawPanel(panel, Color{14, 11, 10, 235});
    DrawTextC(A.fontTitle, "CONTROLES", sw / 2.0f, panel.y + 16 * s, 70 * s, Color{240, 110, 60, 255}, 4);
    float lh = 34 * s, y = panel.y + 110 * s;
    DrawControlsList(panel.x + 40 * s, y, 190 * s, lh, s, 0, 9);
    DrawControlsList(panel.x + W / 2 + 10 * s, y, 170 * s, lh, s, 9, CONTROL_COUNT);
    G.menuSel = 0;
    bool back = Button("VOLVER", sw / 2.0f, panel.y + H - 80 * s, 320 * s, 56 * s, 0, s);
    if (back || IsKeyPressed(KEY_ESCAPE)) { G.state = GS_PAUSE; G.menuSel = 1; }
}

static void UpdateDrawHelp(float s) {
    int sw = ScreenW(), sh = ScreenH();
    DrawDim(0.75f);
    DrawTextC(A.fontTitle, "COMO JUGAR", sw / 2.0f, sh * 0.05f, 80 * s, Color{240, 110, 60, 255}, 4);
    float x1 = sw * 0.06f, x2 = sw * 0.53f, y = sh * 0.20f, lh = 26 * s;
    DrawTextL(A.fontTitle, "CONTROLES", x1, y, 40 * s, Color{255, 200, 140, 255}, 2);
    DrawControlsList(x1, y + 50 * s, 190 * s, lh, s, 0, CONTROL_COUNT);
    DrawTextL(A.fontTitle, "OBJETIVO", x2, y, 40 * s, Color{255, 200, 140, 255}, 2);
    float hh = DrawWrapped(A.fontBody,
        "Sobrevive a las oleadas de mutantes de cada zona. Cada baja te da fichas salitreras: abre la tienda con TAB "
        "para desbloquear armas y granadas, y en la pestana MEJORAS mejorar cada arma por separado. La municion y los "
        "botiquines se compran en la caja de suministros del mapa. No hay curacion automatica: solo recuperas salud al "
        "superar una oleada. Son 4 niveles y cada uno es mas dificil: al final te espera El Capataz.",
        {x2, y + 50 * s, sw * 0.40f, 400}, 22 * s, WHITE);
    DrawTextL(A.fontTitle, "ENEMIGOS", x2, y + 70 * s + hh, 40 * s, Color{255, 200, 140, 255}, 2);
    DrawWrapped(A.fontBody,
        "Caminante (lento)  ·  Corredor (rapido, fragil)  ·  Tanque (masa grande: casi no retrocede)  ·  Anima "
        "(flota en zigzag y atraviesa obstaculos)  ·  El Capataz (lanza rocas con tiro parabolico).  Disparar a la "
        "cabeza hace el doble de dano.",
        {x2, y + 120 * s + hh, sw * 0.40f, 400}, 22 * s, WHITE);
    DrawTextC(A.fontBody, "ESC o clic para volver", sw / 2.0f, sh - 50 * s, 22 * s, ColorAlpha(WHITE, 0.8f));
    if (IsKeyPressed(KEY_ESCAPE) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || IsKeyPressed(KEY_ENTER)) { G.state = GS_MENU; G.menuSel = 2; }
}

// ---------------------------------------------------------------------
//  Configuracion: barras deslizables (raton o flechas) y casillas
// ---------------------------------------------------------------------
static GameState gSettingsReturn = GS_MENU;
static int gDragRow = -1;

static void OpenSettings(GameState from) {
    gSettingsReturn = from;
    G.state = GS_SETTINGS;
    G.menuSel = 0;
    gDragRow = -1;
}

static void UpdateDrawSettings(float s) {
    int sw = ScreenW(), sh = ScreenH();
    DrawDim(0.7f);
    float w = 760 * s, h = 700 * s;
    Rectangle panel = {sw / 2 - w / 2, sh / 2 - h / 2, w, h};
    DrawPanel(panel, Color{12, 10, 10, 230});
    DrawTextC(A.fontTitle, "CONFIGURACION", sw / 2.0f, panel.y + 18 * s, 72 * s, Color{240, 110, 60, 255}, 4);

    struct Slider { const char* label; float* v; float mn, mx, step; const char* fmt; float shown; };
    Slider sl[4] = {
        {"Volumen general", &S.masterVolume, 0, 1, 0.05f, "%.0f%%", S.masterVolume * 100},
        {"Volumen del ambiente", &S.ambientVolume, 0, 1, 0.05f, "%.0f%%", S.ambientVolume * 100},
        {"Sensibilidad del raton", &S.sensitivity, 0.1f, 4.0f, 0.05f, "%.2fx", S.sensitivity},
        {"Campo de vision (FOV)", &S.fov, 60, 110, 1, "%.0f°", S.fov},
    };
    struct Toggle { const char* label; bool* v; };
    Toggle tg[5] = {{"Invertir eje Y del raton", &S.invertY}, {"Mostrar FPS", &S.showFps}, {"Limitar FPS (VSync, recomendado)", &S.vsync},
                    {"Pantalla completa (F11)", &S.fullscreen}, {"Invertir audio izquierda/derecha", &S.swapStereo}};
    const int ROWS = 10;   // 4 barras + 5 casillas + volver
    MenuNav(ROWS);

    float lx = panel.x + 50 * s, rx = panel.x + w - 50 * s, y0 = panel.y + 112 * s, rh = 49 * s;
    float trackW = 300 * s, trackX = rx - trackW - 90 * s;
    bool swapBefore = S.swapStereo;
    Vector2 mouse = GetMousePosition();
    bool changed = false, volumeChanged = false;

    for (int i = 0; i < 9; i++) {
        float y = y0 + i * rh;
        Rectangle row = {panel.x + 20 * s, y - 8 * s, w - 40 * s, rh - 6 * s};
        bool hover = CheckCollisionPointRec(mouse, row);
        if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) G.menuSel = i;
        bool sel = G.menuSel == i;
        if (sel) DrawRectangleRec(row, Color{200, 90, 40, 70});
        if (i < 4) {
            Slider& q = sl[i];
            DrawTextL(A.fontBody, q.label, lx, y, 24 * s, sel ? WHITE : Color{225, 210, 195, 255});
            Rectangle track = {trackX, y + 10 * s, trackW, 8 * s};
            float k = (*q.v - q.mn) / (q.mx - q.mn);
            DrawRectangleRec(track, Color{50, 40, 36, 255});
            DrawRectangle((int)track.x, (int)track.y, (int)(trackW * k), (int)track.height, Color{230, 120, 60, 255});
            DrawCircle((int)(track.x + trackW * k), (int)(track.y + track.height / 2), 11 * s, sel ? WHITE : Color{240, 200, 170, 255});
            DrawTextR(A.fontBody, TextFormat(q.fmt, q.shown), rx, y, 24 * s, Color{255, 215, 140, 255});
            Rectangle grab = {track.x - 12 * s, y - 6 * s, trackW + 24 * s, 34 * s};
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, grab)) gDragRow = i;
            float old = *q.v;
            if (gDragRow == i && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
                float t = Clamp((mouse.x - track.x) / trackW, 0, 1);
                *q.v = q.mn + roundf(t * (q.mx - q.mn) / q.step) * q.step;
            }
            if (sel && (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D))) *q.v = fminf(q.mx, *q.v + q.step);
            if (sel && (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A))) *q.v = fmaxf(q.mn, *q.v - q.step);
            if (*q.v != old) { changed = true; if (i < 2) volumeChanged = true; }
        } else {
            Toggle& t = tg[i - 4];
            DrawTextL(A.fontBody, t.label, lx, y, 24 * s, sel ? WHITE : Color{225, 210, 195, 255});
            Rectangle box = {rx - 30 * s, y, 26 * s, 26 * s};
            DrawRectangleLinesEx(box, 2, Color{240, 200, 170, 255});
            if (*t.v) DrawRectangle((int)(box.x + 5 * s), (int)(box.y + 5 * s), (int)(16 * s), (int)(16 * s), Color{230, 120, 60, 255});
            DrawTextR(A.fontBody, *t.v ? "SI" : "NO", rx - 42 * s, y, 22 * s, Color{255, 215, 140, 255});
            bool click = hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
            bool key = sel && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_RIGHT));
            if (click || key) { *t.v = !*t.v; changed = true; }
        }
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) gDragRow = -1;
    if (changed) ApplySettings();
    if (volumeChanged) PlaySfx(A.sHit, 3, 0.5f, 0.0f);   // sonido de prueba
    if (S.swapStereo != swapBefore) {   // prueba de estereo: este tono debe oirse a la IZQUIERDA
        Camera3D c = GetPlayerCamera(G.player);
        Vector3 F = Vector3Normalize(Vector3Subtract(c.target, c.position));
        Vector3 R = Vector3Normalize(Vector3CrossProduct(F, {0, 1, 0}));
        PlaySfxAt(&A.sHeadshot, 1, Vector3Subtract(c.position, Vector3Scale(R, 3.0f)), 1.0f, 1.0f, 0.0f, 40.0f);
    }

    DrawTextC(A.fontBody, "Al cambiar 'Invertir audio' suena un tono: debe oirse a la IZQUIERDA", sw / 2.0f, panel.y + h - 118 * s, 19 * s, ColorAlpha(WHITE, 0.6f));
    bool back = Button("VOLVER", sw / 2.0f, panel.y + h - 80 * s, 320 * s, 56 * s, 9, s);
    if (back || IsKeyPressed(KEY_ESCAPE)) {
        SaveSettings();
        G.state = gSettingsReturn;
        G.menuSel = gSettingsReturn == GS_PAUSE ? 2 : 3;
        if (gSettingsReturn == GS_PAUSE) GetMouseDelta();
    }
}

// ---------------------------------------------------------------------
//  TIENDA (tecla TAB): pestana ARMAS (desbloquear, municion, granadas)
//  y pestana MEJORAS (4 mejoras independientes por cada arma).
//  El juego queda en pausa mientras esta abierta.
// ---------------------------------------------------------------------
static int gShopTab = 0;      // 0 = armas, 1 = mejoras
static int gShopWeapon = 0;   // arma seleccionada en MEJORAS

static bool ShopButton(Rectangle r, const char* label, bool enabled, float s, Color accent = Color{200, 90, 40, 255}) {
    bool hover = enabled && CheckCollisionPointRec(GetMousePosition(), r);
    Color bg = !enabled ? Color{45, 40, 38, 200} : hover ? accent : ColorAlpha(accent, 0.55f);
    DrawRectangleRec(r, bg);
    DrawRectangleLinesEx(r, 1.5f, enabled ? Color{255, 200, 140, 200} : Color{90, 80, 75, 200});
    DrawTextC(A.fontBody, label, r.x + r.width / 2, r.y + r.height / 2 - 11 * s, 21 * s, enabled ? WHITE : Color{150, 140, 130, 255});
    return hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

static bool Spend(int cost) {
    Player& p = G.player;
    if (p.fichas < cost) { PlaySfx1(A.sDeny, 0.4f); ShowMessage("", "No tienes suficientes fichas", Color{255, 110, 90, 255}, 1.5f); return false; }
    p.fichas -= cost;
    PlaySfx1(A.sBuy, 0.4f);
    return true;
}

// ---------------------------------------------------------------------
//  Caja de suministros (una por mapa): municion para el arma en la mano
//  (E) y botiquin (F). Se usa en tiempo real, sin pausar el juego.
// ---------------------------------------------------------------------
static void HandleSupply() {
    Player& p = G.player;
    gPrompt.clear();
    if (!p.alive) return;
    float d = Vector3Length(Flat(Vector3Subtract(G.level.supplyPos, p.pos)));
    if (d > 2.8f) return;
    WeaponState& ws = p.weapons[p.current];
    int ac = AmmoCost(p.current);
    bool needAmmo = ws.reserve < EffectiveReserve(p.current, ws) || ws.mag < EffectiveMag(p.current, ws);
    bool needHeal = p.health < p.maxHealth;
    std::string a = needAmmo ? std::string("[E] Munición ") + WEAPONS[p.current].name + "  " + FormatInt(ac) : std::string("Munición llena");
    std::string h = needHeal ? std::string("[F] Botiquín +") + std::to_string(MEDKIT_HEAL) + "  " + FormatInt(MEDKIT_PRICE) : std::string("Salud completa");
    gPrompt = a + "      " + h;
    if (IsKeyPressed(KEY_E) && needAmmo && Spend(ac)) {
        ws.mag = EffectiveMag(p.current, ws);
        ws.reserve = EffectiveReserve(p.current, ws);
        p.reloadTimer = 0;
    }
    if (IsKeyPressed(KEY_F) && needHeal && Spend(MEDKIT_PRICE)) {
        p.health = fminf(p.maxHealth, p.health + MEDKIT_HEAL);
        ShowMessage("", TextFormat("+%d de salud", MEDKIT_HEAL), Color{120, 230, 140, 255}, 1.5f);
    }
}

static void DrawModelM(Model* m, Matrix M, Color tint) {
    for (int i = 0; i < m->meshCount; i++) {
        Material& mat = m->materials[m->meshMaterial[i]];
        Color old = mat.maps[MATERIAL_MAP_DIFFUSE].color;
        mat.maps[MATERIAL_MAP_DIFFUSE].color = tint;
        DrawMesh(m->meshes[i], mat, MatrixMultiply(m->transform, M));
        mat.maps[MATERIAL_MAP_DIFFUSE].color = old;
    }
}

static void DrawSupply(float time) {
    Vector3 p = G.level.supplyPos;
    Matrix M = MatrixMultiply(MatrixMultiply(MatrixScale(2.6f, 2.6f, 2.6f), MatrixRotateY(G.level.supplyYaw * DEG2RAD)), MatrixTranslate(p.x, 0, p.z));
    DrawModelM(GetModel("blaster/crate-wide"), M, WHITE);
    // cargador exhibido girando: θ(t) = ω·t
    Matrix C = MatrixMultiply(MatrixMultiply(MatrixScale(2.4f, 2.4f, 2.4f), MatrixRotateY(time * 1.3f)), MatrixTranslate(p.x, 1.45f + 0.08f * sinf(time * 2), p.z));
    SetLitEmissive(0.15f);
    DrawModelM(GetModel("blaster/clip-large"), C, WHITE);
    SetLitEmissive(0.0f);
    DrawCircle3D({p.x, 0.04f, p.z}, 1.6f + 0.08f * sinf(time * 3), {1, 0, 0}, 90, ColorAlpha(Color{255, 220, 90, 255}, 0.55f));
}

static void StatBar(const char* name, float k, float x, float y, float w, float s) {
    DrawTextL(A.fontBody, name, x, y, 17 * s, Color{210, 200, 190, 255});
    DrawRectangle((int)(x + 86 * s), (int)(y + 6 * s), (int)(w - 86 * s), (int)(7 * s), Color{50, 42, 38, 255});
    DrawRectangle((int)(x + 86 * s), (int)(y + 6 * s), (int)((w - 86 * s) * Clamp(k, 0.03f, 1.0f)), (int)(7 * s), Color{230, 140, 70, 255});
}

static void UpdateDrawShop(float s) {
    Player& p = G.player;
    int sw = ScreenW(), sh = ScreenH();
    DrawDim(0.72f);
    float W = 1140 * s, H = 640 * s;
    Rectangle panel = {sw / 2 - W / 2, sh / 2 - H / 2, W, H};
    DrawPanel(panel, Color{14, 11, 10, 240});
    float x0 = panel.x + 30 * s, y0 = panel.y + 20 * s;
    DrawTextL(A.fontTitle, "TIENDA", x0, y0, 64 * s, Color{240, 110, 60, 255}, 4);
    DrawCoin(panel.x + W - 250 * s, y0 + 34 * s, 15 * s);
    DrawTextL(A.fontTitle, FormatInt(p.fichas).c_str(), panel.x + W - 226 * s, y0 + 12 * s, 46 * s, Color{255, 215, 110, 255}, 2);
    DrawTextL(A.fontBody, "fichas", panel.x + W - 226 * s + MeasureTextEx(A.fontTitle, FormatInt(p.fichas).c_str(), 46 * s, 2).x + 8 * s, y0 + 30 * s, 20 * s, Color{220, 190, 120, 255});

    // pestanas
    const char* tabs[2] = {"ARMAS", "MEJORAS"};
    for (int i = 0; i < 2; i++) {
        Rectangle t = {x0 + 250 * s + i * 190 * s, y0 + 14 * s, 175 * s, 46 * s};
        bool sel = gShopTab == i, hover = CheckCollisionPointRec(GetMousePosition(), t);
        DrawRectangleRec(t, sel ? Color{200, 90, 40, 230} : hover ? Color{70, 45, 35, 230} : Color{30, 24, 22, 230});
        DrawRectangleLinesEx(t, 2, sel ? Color{255, 200, 140, 255} : Color{110, 90, 75, 200});
        DrawTextC(A.fontTitle, tabs[i], t.x + t.width / 2, t.y + 6 * s, 36 * s, WHITE, 2);
        if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) gShopTab = i;
    }
    if (IsKeyPressed(KEY_Q) || IsKeyPressed(KEY_LEFT)) gShopTab = 0;
    if (IsKeyPressed(KEY_E) || IsKeyPressed(KEY_RIGHT)) gShopTab = 1;
    float cy = y0 + 90 * s;
    DrawRectangle((int)x0, (int)(cy - 12 * s), (int)(W - 60 * s), 2, Color{200, 140, 90, 140});

    if (gShopTab == 0) {
        // ---- ARMAS: 4 tarjetas de armas + granadas ----
        float gap = 14 * s, cw = (W - 60 * s - 4 * gap) / 5, ch = 440 * s;
        for (int w = 0; w < W_COUNT; w++) {
            WeaponState& ws = p.weapons[w];
            const WeaponDef& d = WEAPONS[w];
            Rectangle r = {x0 + w * (cw + gap), cy, cw, ch};
            bool cur = ws.owned && p.current == w;
            DrawRectangleRec(r, cur ? Color{60, 34, 24, 230} : Color{26, 21, 19, 230});
            DrawRectangleLinesEx(r, cur ? 3.0f : 1.5f, ws.owned ? Color{230, 160, 100, 220} : Color{100, 85, 75, 200});
            float tx = r.x + 14 * s, tw = cw - 28 * s, ty = r.y + 14 * s;
            DrawTextL(A.fontTitle, d.name, tx, ty, 34 * s, ws.owned ? WHITE : Color{200, 190, 180, 255}, 2);
            DrawTextL(A.fontBody, d.automatic ? "Automática" : (d.pellets > 1 ? TextFormat("%d perdigones", d.pellets) : "Semiautomática"), tx, ty + 40 * s, 17 * s, Color{170, 160, 150, 255});
            float y = ty + 74 * s;
            StatBar("Daño", EffectiveDamage(w, ws) * d.pellets / 180.0f, tx, y, tw, s); y += 26 * s;
            StatBar("Cadencia", d.fireRate / 10.0f, tx, y, tw, s); y += 26 * s;
            StatBar("Cargador", EffectiveMag(w, ws) / 40.0f, tx, y, tw, s); y += 26 * s;
            StatBar("Precisión", 1.0f - EffectiveSpread(w, ws) / 0.1f, tx, y, tw, s); y += 26 * s;
            StatBar("Impulso", d.impulse / 22.0f, tx, y, tw, s); y += 34 * s;
            if (ws.owned) {
                DrawTextL(A.fontBody, TextFormat("Balas: %d / %d", ws.mag, ws.reserve), tx, y, 19 * s, WHITE); y += 26 * s;
                DrawTextL(A.fontBody, TextFormat("Mejoras: %d de %d", UpgradeTotal(ws), UP_COUNT * UP_MAX), tx, y, 17 * s, Color{255, 190, 90, 255});
                y += 26 * s;
                DrawWrapped(A.fontBody, TextFormat("Munición: %s en la caja de suministros", FormatInt(AmmoCost(w)).c_str()), {tx, y, tw, 60}, 16 * s, Color{190, 170, 120, 255});
                if (ShopButton({tx, r.y + ch - 54 * s, tw, 40 * s}, cur ? "Equipada" : "Equipar", !cur, s)) {
                    p.current = w; p.switchTimer = 0.35f; p.reloadTimer = 0;
                }
            } else {
                DrawTextL(A.fontBody, "Bloqueada", tx, y, 19 * s, Color{200, 120, 100, 255});
                if (ShopButton({tx, r.y + ch - 54 * s, tw, 40 * s}, TextFormat("Desbloquear  %s", FormatInt(d.price).c_str()), true, s, Color{40, 130, 170, 255}) && Spend(d.price)) {
                    ws.owned = true;
                    ws.mag = EffectiveMag(w, ws);
                    ws.reserve = EffectiveReserve(w, ws);
                    p.current = w; p.switchTimer = 0.35f; p.reloadTimer = 0;
                    ShowMessage("", std::string("Desbloqueaste: ") + d.name, Color{120, 220, 255, 255}, 2.0f);
                }
            }
        }
        // tarjeta de granadas
        Rectangle r = {x0 + 4 * (cw + gap), cy, cw, ch};
        DrawRectangleRec(r, Color{26, 21, 19, 230});
        DrawRectangleLinesEx(r, 1.5f, Color{180, 140, 90, 200});
        float tx = r.x + 14 * s, tw = cw - 28 * s;
        DrawTextL(A.fontTitle, "GRANADAS", tx, r.y + 14 * s, 34 * s, WHITE, 2);
        DrawWrapped(A.fontBody, "Mantén G para ver la parábola y suelta para lanzar. Explotan a los 2 s con daño en un radio de 6,5 m.", {tx, r.y + 60 * s, tw, 200}, 17 * s, Color{190, 180, 170, 255});
        for (int i = 0; i < 4; i++) DrawCircle((int)(tx + 14 * s + i * 30 * s), (int)(r.y + 230 * s), 11 * s, i < p.grenades ? Color{120, 170, 90, 255} : Color{60, 60, 60, 200});
        DrawTextL(A.fontBody, TextFormat("Tienes %d de 4", p.grenades), tx, r.y + 254 * s, 19 * s, WHITE);
        if (ShopButton({tx, r.y + ch - 54 * s, tw, 40 * s}, p.grenades < 4 ? TextFormat("Rellenar  %s", FormatInt(GRENADE_PRICE).c_str()) : "Completas", p.grenades < 4, s, Color{170, 100, 40, 255}) && Spend(GRENADE_PRICE))
            p.grenades = 4;
    } else {
        // ---- MEJORAS: lista de armas a la izquierda, sus 4 mejoras a la derecha ----
        float lw = 250 * s;
        for (int w = 0; w < W_COUNT; w++) {
            Rectangle r = {x0, cy + w * 62 * s, lw, 54 * s};
            bool sel = gShopWeapon == w, hover = CheckCollisionPointRec(GetMousePosition(), r);
            DrawRectangleRec(r, sel ? Color{200, 90, 40, 220} : hover ? Color{70, 45, 35, 220} : Color{30, 24, 22, 220});
            DrawRectangleLinesEx(r, 1.5f, sel ? Color{255, 200, 140, 255} : Color{110, 90, 75, 200});
            DrawTextL(A.fontTitle, WEAPONS[w].name, r.x + 14 * s, r.y + 9 * s, 34 * s, p.weapons[w].owned ? WHITE : Color{150, 140, 130, 255}, 2);
            DrawTextR(A.fontBody, p.weapons[w].owned ? TextFormat("%d/%d", UpgradeTotal(p.weapons[w]), UP_COUNT * UP_MAX) : "bloqueada", r.x + lw - 12 * s, r.y + 17 * s, 18 * s, Color{255, 200, 130, 255});
            if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) gShopWeapon = w;
        }
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) gShopWeapon = (gShopWeapon + 1) % W_COUNT;
        if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) gShopWeapon = (gShopWeapon + W_COUNT - 1) % W_COUNT;
        int w = gShopWeapon;
        WeaponState& ws = p.weapons[w];
        float rx = x0 + lw + 30 * s, rw = panel.x + W - 30 * s - rx;
        DrawTextL(A.fontTitle, TextFormat("MEJORAS DE %s", WEAPONS[w].name), rx, cy - 4 * s, 40 * s, Color{255, 210, 160, 255}, 2);
        if (!ws.owned) {
            DrawWrapped(A.fontBody, "Primero desbloquea esta arma en la pestaña ARMAS. Cada arma tiene sus propias mejoras: mejorar una no afecta a las demás.",
                        {rx, cy + 60 * s, rw, 200}, 22 * s, Color{220, 200, 180, 255});
        } else {
            for (int u = 0; u < UP_COUNT; u++) {
                float ry = cy + 54 * s + u * 98 * s;
                Rectangle row = {rx, ry, rw, 88 * s};
                DrawRectangleRec(row, Color{26, 21, 19, 230});
                DrawRectangleLinesEx(row, 1.5f, Color{110, 90, 75, 200});
                int lv = ws.up[u];
                DrawTextL(A.fontTitle, UPGRADE_NAMES[u], rx + 16 * s, ry + 10 * s, 32 * s, WHITE, 2);
                DrawTextL(A.fontBody, UPGRADE_DESC[u], rx + 16 * s, ry + 50 * s, 18 * s, Color{180, 170, 160, 255});
                for (int k = 0; k < UP_MAX; k++) {   // niveles: cuadros llenos
                    Rectangle pip = {rx + 230 * s + k * 30 * s, ry + 16 * s, 22 * s, 22 * s};
                    if (k < lv) DrawRectangleRec(pip, Color{240, 150, 70, 255});
                    DrawRectangleLinesEx(pip, 2, Color{240, 180, 120, 255});
                }
                // valor actual -> siguiente
                WeaponState next = ws;
                if (lv < UP_MAX) next.up[u]++;
                const char* val = "";
                switch (u) {
                    case UP_DAMAGE: val = TextFormat("%.0f -> %.0f", EffectiveDamage(w, ws), EffectiveDamage(w, next)); break;
                    case UP_MAG: val = TextFormat("%d -> %d balas", EffectiveMag(w, ws), EffectiveMag(w, next)); break;
                    case UP_RELOAD: val = TextFormat("%.2f s -> %.2f s", EffectiveReload(w, ws), EffectiveReload(w, next)); break;
                    default: val = TextFormat("%.3f -> %.3f rad", EffectiveSpread(w, ws), EffectiveSpread(w, next)); break;
                }
                if (lv < UP_MAX) DrawTextL(A.fontBody, val, rx + 340 * s, ry + 16 * s, 19 * s, Color{140, 220, 255, 255});
                Rectangle btn = {rx + rw - 230 * s, ry + 22 * s, 210 * s, 44 * s};
                if (lv >= UP_MAX) ShopButton(btn, "Nivel máximo", false, s);
                else {
                    int cost = UpgradeCost(w, u, lv);
                    if (ShopButton(btn, TextFormat("Mejorar  %s", FormatInt(cost).c_str()), true, s, Color{150, 70, 190, 255}) && Spend(cost)) {
                        int oldMag = EffectiveMag(w, ws);
                        ws.up[u]++;
                        if (u == UP_MAG) { ws.mag += EffectiveMag(w, ws) - oldMag; ws.reserve = EffectiveReserve(w, ws); }
                        ShowMessage("", TextFormat("%s: %s nivel %d", WEAPONS[w].name, UPGRADE_NAMES[u], ws.up[u]), Color{230, 150, 255, 255}, 2.0f);
                    }
                }
            }
        }
    }
    DrawTextC(A.fontBody, "TAB o ESC: cerrar  ·  Q / E: cambiar de pestaña  ·  el juego está en pausa", sw / 2.0f, panel.y + H - 34 * s, 19 * s, ColorAlpha(WHITE, 0.65f));
}

static void DrawStatsCard(const Stats& st, float s, float y, bool total) {
    int sw = ScreenW();
    float acc = st.shots > 0 ? 100.0f * st.hits / st.shots : 0;
    std::string lines[] = {
        TextFormat("Bajas: %d", st.kills), TextFormat("Disparos a la cabeza: %d", st.headshots),
        TextFormat("Precision: %.0f%%", acc), std::string("Fichas ganadas: ") + FormatInt(st.fichasEarned),
        TextFormat("Tiempo: %d:%02d", (int)st.time / 60, (int)st.time % 60)};
    (void)total;
    for (int i = 0; i < 5; i++) DrawTextC(A.fontBody, lines[i].c_str(), sw / 2.0f, y + i * 34 * s, 26 * s, WHITE);
}

// =====================================================================
//  Actualizacion principal
// =====================================================================
static void UpdateWaves(float dt) {
    const LevelDef* d = G.level.def;
    int L = G.levelIndex;
    if (gLevelEndTimer > 0) {
        gLevelEndTimer -= dt;
        if (gLevelEndTimer <= 0) {
            gTotal.kills += G.stats.kills; gTotal.headshots += G.stats.headshots; gTotal.shots += G.stats.shots;
            gTotal.hits += G.stats.hits; gTotal.fichasEarned += G.stats.fichasEarned; gTotal.time += G.stats.time;
            G.state = (L == NUM_LEVELS - 1) ? GS_VICTORY : GS_LEVEL_DONE;
            G.menuSel = 0;
            // desbloquea el siguiente nivel y guarda el inventario con el que se llega a el
            if (!gPractice && L + 1 < NUM_LEVELS) {
                if (gUnlocked < L + 2) gUnlocked = L + 2;
                CaptureCheckpoint(L + 1);
                SaveProgress();
            }
        }
        return;
    }
    if (G.phase == WP_BREAK) {
        G.phaseTimer -= dt;
        if (IsKeyPressed(KEY_N)) G.phaseTimer = 0;
        if (G.phaseTimer <= 0) {
            G.wave++;
            G.phase = WP_ACTIVE;
            G.toSpawn = WaveCount(L, G.wave);
            G.spawnTimer = 0.5f;
            bool bossWave = d->boss && G.wave == d->waves;
            if (bossWave) G.toSpawn = 10;
            ShowMessage(TextFormat("OLEADA %d", G.wave), bossWave ? "¡El Capataz ha despertado!" : (G.wave == d->waves ? "Oleada final" : "Sobrevive"), Color{235, 70, 40, 255}, 3.0f);
            PlaySfx1(A.sWaveStart, 0.5f);
        }
        return;
    }
    // fase activa: aparicion de enemigos
    bool bossWave = d->boss && G.wave == d->waves;
    if (bossWave && !G.bossSpawned) {
        Vector3 sp = {0, 0, 16};
        SpawnEnemy(E_BOSS, sp, 1.0f, 1.0f);
        for (int i = 0; i < (int)G.enemies.size(); i++) if (G.enemies[i].type == E_BOSS && G.enemies[i].state != EN_DEAD) G.bossIndex = i;
        G.bossSpawned = true;
    }
    G.spawnTimer -= dt;
    if (G.toSpawn > 0 && G.spawnTimer <= 0 && AliveEnemies() < AliveCap(L, G.wave)) {
        // punto de aparicion lejos del jugador
        std::vector<Vector3> cands;
        for (auto& sp : G.level.spawns) if (Vector3Distance(sp, G.player.pos) > 11.0f) cands.push_back(sp);
        if (cands.empty()) cands = G.level.spawns;
        Vector3 sp = cands[GetRandomValue(0, (int)cands.size() - 1)];
        sp = Vector3Add(sp, {Frand(-1.5f, 1.5f), 0, Frand(-1.5f, 1.5f)});
        ResolveCircleVsWorld(G.level, sp, 0.5f, 1.8f);
        float hpMul = 1.3f + 0.12f * (G.wave - 1) + 0.30f * L;
        float spMul = 1.05f + 0.04f * (G.wave - 1) + 0.06f * L;
        SpawnEnemy(PickType(L, G.wave), sp, hpMul, spMul);
        G.toSpawn--;
        G.spawnTimer = SpawnInterval(L, G.wave);
    }
    bool bossAlive = false;
    if (bossWave && G.bossIndex >= 0) {
        Enemy& b = G.enemies[G.bossIndex];
        bossAlive = b.type == E_BOSS && b.state != EN_DEAD && b.state != EN_DYING;
        if (!bossAlive) G.toSpawn = 0;
    }
    if (G.toSpawn == 0 && AliveEnemies() == 0 && !bossAlive) {
        int bonus = 40 * G.wave + 60 * L;
        AddFichas(bonus, {0, 0, 0});
        G.player.health = fminf(G.player.maxHealth, G.player.health + WAVE_HEAL);   // unica curacion gratis
        PlaySfx1(A.sWaveEnd, 0.45f);
        if (G.wave >= d->waves) {
            ShowMessage("ZONA DESPEJADA", TextFormat("+%d fichas de bonificacion", bonus), Color{255, 210, 110, 255}, 3.5f);
            gLevelEndTimer = 3.5f;
        } else {
            ShowMessage("OLEADA SUPERADA", TextFormat("+%d fichas  ·  +%d de salud  ·  TAB: tienda", bonus, WAVE_HEAL), Color{120, 230, 140, 255}, 3.0f);
            G.phase = WP_BREAK;
            G.phaseTimer = 12.0f;
        }
    }
}

void GameUpdate(float dt) {
    G.realTime += dt;
    UpdateVoices();   // los gemidos siguen la posicion de su zombie
    G.collisionTests = 0;
    if (IsKeyPressed(KEY_F11)) { S.fullscreen = !S.fullscreen; ApplySettings(); SaveSettings(); }
    if (G.msg.life > 0) G.msg.life -= dt;

    switch (G.state) {
        case GS_SPLASH:
            LockCursor(false);
            break;
        case GS_MENU: case GS_LEVEL_SELECT: case GS_HELP:
            LockCursor(false);
            G.menuCamAngle += dt * 0.08f;
            for (auto& e : G.enemies) e.animT += dt * 1.5f;
            break;
        case GS_PLAY: {
            LockCursor(true);
            if (IsKeyPressed(KEY_ESCAPE) || (!IsWindowFocused() && gTestFrames < 0 && !G.autoRun)) { G.state = GS_PAUSE; G.menuSel = 0; break; }
            if (IsKeyPressed(KEY_F1)) G.showPhysics = !G.showPhysics;
            if (IsKeyPressed(KEY_TAB) && G.player.alive) { G.state = GS_SHOP; G.player.grenadeHold = 0; LockCursor(false); break; }
            // teclas de presentacion (demo)
            if (IsKeyPressed(KEY_F9)) {
                G.toSpawn = 0;
                for (auto& e : G.enemies) if (e.state != EN_DEAD && e.state != EN_DYING) DamageEnemy(e, 1e6f, {0, 0, 0}, false);
            }
            if (IsKeyPressed(KEY_F10)) AddFichas(5000, {0, 0, 0});
            G.time += dt;
            G.stats.time += dt;
            UpdatePlayer(dt);
            UpdateEnemies(dt);
            UpdateProjectiles(dt);
            UpdateFx(dt);
            HandleSupply();
            if (G.player.alive) UpdateWaves(dt);
            else {
                gDeathTimer += dt;
                G.player.landKick = fminf(1.2f, gDeathTimer * 1.2f);   // la camara cae al suelo
                if (gDeathTimer > 2.5f) { G.state = GS_GAMEOVER; G.menuSel = 0; }
            }
        } break;
        case GS_PAUSE:
            LockCursor(false);
            if (IsKeyPressed(KEY_ESCAPE)) { G.state = GS_PLAY; GetMouseDelta(); }
            break;
        case GS_CONTROLS:
            LockCursor(false);
            break;
        case GS_SHOP:
            LockCursor(false);
            if (IsKeyPressed(KEY_TAB) || IsKeyPressed(KEY_ESCAPE)) { G.state = GS_PLAY; LockCursor(true); GetMouseDelta(); }
            break;
        case GS_SETTINGS:
            LockCursor(false);
            if (gSettingsReturn == GS_MENU) {
                G.menuCamAngle += dt * 0.08f;
                for (auto& e : G.enemies) e.animT += dt * 1.5f;
            }
            break;
        case GS_LEVEL_DONE: case GS_GAMEOVER: case GS_VICTORY:
            LockCursor(false);
            UpdateFx(dt);
            break;
    }
}

// =====================================================================
//  Dibujo principal
// =====================================================================
void GameDraw() {
    BeginDrawing();
    float s = UiScale();
    int sw = ScreenW(), sh = ScreenH();

    Camera3D cam;
    bool menuish = G.state == GS_MENU || G.state == GS_LEVEL_SELECT || G.state == GS_HELP ||
                   (G.state == GS_SETTINGS && gSettingsReturn == GS_MENU);
    if (menuish) {
        float a = G.menuCamAngle;
        cam.position = {sinf(a) * 4.0f, 2.2f, -3.0f + cosf(a) * 1.5f};
        cam.target = {0.5f, 1.6f, 8.0f};
        cam.up = {0, 1, 0};
        cam.fovy = 60;
        cam.projection = CAMERA_PERSPECTIVE;
    } else {
        cam = GetPlayerCamera(G.player);
    }
    bool inGame = G.state == GS_PLAY || G.state == GS_PAUSE || G.state == GS_SHOP || G.state == GS_CONTROLS || (G.state == GS_SETTINGS && gSettingsReturn == GS_PAUSE);
    if (G.state == GS_SPLASH) {   // pantalla de inicio: sin escena 3D
        UpdateDrawSplash(s, GetFrameTime());
        if (S.showFps) DrawTextR(A.fontBody, TextFormat("%d FPS", GetFPS()), sw - 12.0f, 8.0f, 20 * s, Color{140, 255, 140, 230});
        gFrame++;
        if (gTestFrames >= 0 && gFrame == gTestFrames) { rlDrawRenderBatchActive(); TakeScreenshot(gTestOut); G.quit = true; }
        EndDrawing();
        return;
    }
    DrawScene(cam, inGame);

    switch (G.state) {
        case GS_MENU: UpdateDrawMenu(s); break;
        case GS_SETTINGS:
            if (gSettingsReturn == GS_PAUSE) DrawHUD();
            UpdateDrawSettings(s);
            break;
        case GS_LEVEL_SELECT: UpdateDrawLevelSelect(s); break;
        case GS_HELP: UpdateDrawHelp(s); break;
        case GS_PLAY: DrawHUD(); break;
        case GS_CONTROLS:
            DrawHUD();
            UpdateDrawControls(s);
            break;
        case GS_SHOP:
            DrawHUD();
            UpdateDrawShop(s);
            break;
        case GS_PAUSE: {
            DrawHUD();
            DrawDim(0.6f);
            DrawTextC(A.fontTitle, "PAUSA", sw / 2.0f, sh * 0.18f, 110 * s, Color{240, 110, 60, 255}, 6);
            const char* items[] = {"CONTINUAR", "CONTROLES", "CONFIGURACION", "REINICIAR NIVEL", "MENU PRINCIPAL"};
            MenuNav(5);
            for (int i = 0; i < 5; i++)
                if (Button(items[i], sw / 2.0f, sh * 0.36f + i * 66 * s, 420 * s, 54 * s, i, s)) {
                    if (i == 0) { G.state = GS_PLAY; GetMouseDelta(); }
                    else if (i == 1) { G.state = GS_CONTROLS; }
                    else if (i == 2) OpenSettings(GS_PAUSE);
                    else if (i == 3) { G.player = G.savedPlayer; StartLevel(G.levelIndex); }
                    else { SetupMenuScene(); G.state = GS_MENU; G.menuSel = 0; }
                    break;
                }
        } break;
        case GS_GAMEOVER: {
            DrawDim(0.65f);
            DrawRectangle(0, 0, sw, sh, ColorAlpha(Color{120, 0, 0, 255}, 0.25f));
            DrawTextC(A.fontTitle, "HAS CAIDO", sw / 2.0f, sh * 0.16f, 130 * s, Color{230, 50, 40, 255}, 6);
            DrawTextC(A.fontBody, TextFormat("Llegaste a la oleada %d de %d en %s", G.wave, G.level.def->waves, G.level.def->name), sw / 2.0f, sh * 0.36f, 26 * s, WHITE);
            const char* items[] = {"REINTENTAR NIVEL", "MENU PRINCIPAL"};
            MenuNav(2);
            for (int i = 0; i < 2; i++)
                if (Button(items[i], sw / 2.0f, sh * 0.50f + i * 70 * s, 420 * s, 56 * s, i, s)) {
                    if (i == 0) { G.player = G.savedPlayer; StartLevel(G.levelIndex); }
                    else { SetupMenuScene(); G.state = GS_MENU; G.menuSel = 0; }
                }
        } break;
        case GS_LEVEL_DONE: {
            DrawDim(0.6f);
            DrawTextC(A.fontTitle, "ZONA DESPEJADA", sw / 2.0f, sh * 0.10f, 110 * s, Color{255, 200, 110, 255}, 6);
            DrawTextC(A.fontBody, G.level.def->name, sw / 2.0f, sh * 0.27f, 28 * s, Color{240, 220, 200, 255});
            DrawStatsCard(G.stats, s, sh * 0.36f, false);
            if (gPractice) {
                DrawTextC(A.fontBody, "Modo prueba: el progreso no se guarda", sw / 2.0f, sh * 0.66f, 22 * s, Color{255, 200, 120, 255});
                G.menuSel = 0;
                if (Button("VOLVER AL MENU", sw / 2.0f, sh * 0.74f, 420 * s, 60 * s, 0, s)) { SetupMenuScene(); G.state = GS_MENU; }
            } else {
                DrawTextC(A.fontBody, TextFormat("¡Nivel %d desbloqueado!  Tu progreso se guardó.", G.levelIndex + 2), sw / 2.0f, sh * 0.64f, 22 * s, Color{140, 230, 150, 255});
                const char* items[] = {"CONTINUAR AL SIGUIENTE NIVEL", "MENU PRINCIPAL"};
                MenuNav(2);
                if (Button(items[0], sw / 2.0f, sh * 0.71f, 560 * s, 58 * s, 0, s)) StartLevel(G.levelIndex + 1);
                else if (Button(items[1], sw / 2.0f, sh * 0.71f + 70 * s, 560 * s, 58 * s, 1, s)) { SetupMenuScene(); G.state = GS_MENU; G.menuSel = 0; }
            }
        } break;
        case GS_VICTORY: {
            DrawDim(0.6f);
            DrawTextC(A.fontTitle, "¡SOBREVIVISTE!", sw / 2.0f, sh * 0.08f, 120 * s, Color{255, 210, 110, 255}, 6);
            DrawWrapped(A.fontBody, "El Capataz ha caido y la fuga de la planta esta controlada. La pampa vuelve al silencio... por ahora.",
                        {sw / 2 - 420 * s, sh * 0.26f, 840 * s, 100}, 26 * s, Color{240, 225, 205, 255});
            DrawStatsCard(gTotal, s, sh * 0.40f, true);
            G.menuSel = 0;
            if (Button("VOLVER AL MENU", sw / 2.0f, sh * 0.76f, 420 * s, 60 * s, 0, s)) { SetupMenuScene(); G.state = GS_MENU; }
        } break;
    }

    if (S.showFps) DrawTextR(A.fontBody, TextFormat("%d FPS", GetFPS()), sw - 12.0f, 8.0f, 20 * s, Color{140, 255, 140, 230});

    // fundido desde negro al llegar al menu tras la pantalla de inicio
    if (gMenuFade > 0) { DrawRectangle(0, 0, sw, sh, ColorAlpha(BLACK, gMenuFade)); gMenuFade -= GetFrameTime() * 1.5f; }

    // modo prueba: captura automatica
    gFrame++;
    if (gTestFrames >= 0 && gFrame == gTestFrames) {
        rlDrawRenderBatchActive();
        TakeScreenshot(gTestOut);
        G.quit = true;
    }
    EndDrawing();
}

// =====================================================================
void GameSetTest(int level, int frames, float yawDeg, int mode, const char* out) {
    gTestFrames = frames;
    gTestMode = mode;
    gTestYaw = yawDeg;
    gTestOut = out;
    if (mode == 16) return;  // captura de la pantalla de inicio
    if (mode == 18) { G.state = GS_LEVEL_SELECT; return; }  // captura de la seleccion de niveles
    if (mode == 19) {   // prueba de progreso: completa el nivel 1 al instante (SI guarda)
        NewGame(0, false);
        G.player.fichas = 2345;
        G.player.weapons[W_SHOTGUN].owned = true;
        G.player.weapons[W_SHOTGUN].up[UP_DAMAGE] = 2;
        G.wave = G.level.def->waves;
        G.phase = WP_ACTIVE;
        G.toSpawn = 0;
        return;
    }
    if (mode == 9) { G.state = GS_MENU; return; }  // captura del menu
    if (mode == 17) {   // exporta el logo en alta resolucion (logo.png)
        RenderTexture2D rt = LoadRenderTexture(1024, 1024);
        BeginTextureMode(rt); ClearBackground(BLANK); DrawLogo({512, 512}, 440, 1.0f, 1.0f); EndTextureMode();
        Image img = LoadImageFromTexture(rt.texture); ImageFlipVertical(&img); ExportImage(img, "logo.png"); UnloadImage(img);
        G.quit = true; return;
    }
    if (mode == 10) { OpenSettings(GS_MENU); return; }
    NewGame(level, true);   // las pruebas no tocan el progreso guardado
    G.state = GS_PLAY;
    G.player.yaw = yawDeg * DEG2RAD;
    if (mode == 1 || mode == 2 || mode == 20) {
        // enemigos de muestra frente al jugador
        Vector3 f = {sinf(G.player.yaw), 0, cosf(G.player.yaw)};
        Vector3 r = {-f.z, 0, f.x};
        EnemyType ts[] = {E_WALKER, E_RUNNER, E_TANK, E_GHOST, E_BOSS};
        int n = mode == 2 ? 5 : 4;
        for (int i = 0; i < n; i++) {
            float dist = (i == 4 ? 14.0f : 6.5f);
            Vector3 pos = Vector3Add(G.player.pos, Vector3Add(Vector3Scale(f, dist), Vector3Scale(r, (i - 1.5f) * 2.2f)));
            if (i == 4) pos = Vector3Add(G.player.pos, Vector3Scale(f, dist));
            SpawnEnemy(ts[i], pos, 1, 0.01f);
            Enemy& e = G.enemies.back();
            e.state = EN_CHASE;
            if (e.type != E_GHOST) e.pos.y = 0;
        }
        G.phaseTimer = 999;
    }
    if (mode == 3 || mode == 20) G.showPhysics = true;   // 20 = enemigos + panel de fisica
    if (mode == 11 || mode == 12) {   // tienda
        G.state = GS_SHOP;
        gShopTab = mode == 11 ? 0 : 1;
        gShopWeapon = W_SHOTGUN;
        G.player.weapons[W_SHOTGUN].up[UP_DAMAGE] = 2;
        G.player.weapons[W_SHOTGUN].up[UP_MAG] = 1;
    }
    if (mode == 13) G.player.crouchToggle = true;
    if (mode == 14) {   // frente a la caja de suministros, con dano y municion gastada
        Vector3 sp = G.level.supplyPos;
        G.player.pos = {sp.x, 0, sp.z + (sp.z < 0 ? 3.4f : -3.4f)};
        G.player.yaw = sp.z < 0 ? PI : 0;
        G.player.pitch = -0.12f;
        G.player.health = 60;
        G.player.weapons[W_PISTOL].reserve = 10;
    }
    if (mode == 15) G.state = GS_CONTROLS;
    if (mode == 21) {   // primer plano de El Capataz
        Vector3 f = {sinf(G.player.yaw), 0, cosf(G.player.yaw)};
        SpawnEnemy(E_BOSS, Vector3Add(G.player.pos, Vector3Scale(f, 10.0f)), 1, 0.01f);
        G.enemies.back().state = EN_CHASE;
        G.enemies.back().pos.y = 0;
        G.phaseTimer = 999;
    }
}

void GameInit() {
    G = Game();
    G.enemies.reserve(400);
    G.projectiles.reserve(64);
    G.particles.reserve(2000);
    InitVoices();
    for (int i = 0; i < 300; i++) {
        Vector3 d = Vector3Normalize({Frand(-1, 1), Frand(0.08f, 1), Frand(-1, 1)});
        gStars.push_back(Vector3Scale(d, 450));
    }
    SetupMenuScene();
    LoadProgress();
    G.state = GS_SPLASH;   // primero la pantalla de inicio con el logo
    G.menuSel = 0;
    SetLogoIcon();
}

void GameShutdown() {
    if (G.levelLoaded) FreeLevel(G.level);
}
