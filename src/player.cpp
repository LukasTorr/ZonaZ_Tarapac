// =====================================================================
//  player.cpp - Jugador en primera persona: camara (perspectiva),
//  movimiento con aceleracion y gravedad, colisiones, armas (rayos),
//  retroceso (resorte amortiguado) y granadas.
// =====================================================================
#include "game.h"
#include <cmath>
#include <algorithm>

// Tabla de armas -------------------------------------------------------
//                name            modelo               dano  cad  disp   perd mag  res   recarga auto  retro  impulso pen precio fovADS  offset(der,abajo,adel)  escala  fogonazo
const WeaponDef WEAPONS[W_COUNT] = {
    {"PISTOLA",      "blaster/blaster-b", 20,  4.0f, 0.014f, 1, 12, 96,  1.3f, false, 0.035f, 6.0f,  1, 0,    62, {0.20f, 0.20f, 0.42f}, 0.60f, Color{255, 200, 120, 255}},
    {"ESCOPETA",     "blaster/blaster-g", 16,  1.25f, 0.085f, 9, 6, 42,  2.2f, false, 0.10f,  4.0f,  1, 2000,  65, {0.22f, 0.22f, 0.40f}, 0.62f, Color{255, 170, 90, 255}},
    {"RIFLE",        "blaster/blaster-q", 30,  10.0f, 0.024f, 1, 30, 240, 2.0f, true,  0.018f, 5.0f,  1, 3500, 58, {0.21f, 0.22f, 0.40f}, 0.55f, Color{255, 220, 140, 255}},
    {"FUSIL PAMPA",  "blaster/blaster-f", 150, 1.1f, 0.060f, 1, 5,  35,  2.6f, false, 0.13f,  22.0f, 4, 5000, 22, {0.20f, 0.22f, 0.36f}, 0.55f, Color{180, 220, 255, 255}},
};

// ---- Mejoras por arma: cada tipo tiene 3 niveles independientes ----
const char* UPGRADE_NAMES[UP_COUNT] = {"DAÑO", "CARGADOR", "RECARGA", "PRECISIÓN"};
const char* UPGRADE_DESC[UP_COUNT] = {"+25% de daño por nivel", "+30% de balas por cargador por nivel",
                                      "-15% de tiempo de recarga por nivel", "-22% de dispersión y -18% de retroceso por nivel"};

float EffectiveDamage(int w, const WeaponState& ws) { return WEAPONS[w].damage * (1.0f + 0.25f * ws.up[UP_DAMAGE]); }
int   EffectiveMag(int w, const WeaponState& ws) { return (int)(WEAPONS[w].magSize * (1.0f + 0.30f * ws.up[UP_MAG]) + 0.5f); }
int   EffectiveReserve(int w, const WeaponState& ws) { return (int)(WEAPONS[w].reserveMax * (1.0f + 0.30f * ws.up[UP_MAG])); }
float EffectiveReload(int w, const WeaponState& ws) { return WEAPONS[w].reloadTime * (1.0f - 0.15f * ws.up[UP_RELOAD]); }
float EffectiveSpread(int w, const WeaponState& ws) { return WEAPONS[w].spread * (1.0f - 0.22f * ws.up[UP_ACCURACY]); }
float EffectiveRecoil(int w, const WeaponState& ws) { return WEAPONS[w].recoil * (1.0f - 0.18f * ws.up[UP_ACCURACY]); }
int   UpgradeTotal(const WeaponState& ws) { int t = 0; for (int i = 0; i < UP_COUNT; i++) t += ws.up[i]; return t; }
// precio: base segun el arma, crece con el nivel (1x, 2x, 3x)
int UpgradeCost(int w, int type, int level) {
    int base = w == W_PISTOL ? 700 : 500 + WEAPONS[w].price / 3;
    if (type == UP_DAMAGE) base += base / 2;   // el dano es la mejora mas valiosa
    return base * (level + 1) / 50 * 50;
}
int AmmoCost(int w) { return w == W_PISTOL ? 250 : 300 + WEAPONS[w].price / 8; }

void InitPlayer(Player& p, Vector3 start, float yaw) {
    p = Player();
    p.pos = start;
    p.yaw = yaw;
    p.pitch = 0;
    p.health = p.maxHealth = 100;
    p.onGround = true;
    p.fichas = 500;
    p.current = W_PISTOL;
    p.weapons[W_PISTOL] = {true, 0, 60, {0, 0, 0, 0}};
    p.weapons[W_PISTOL].mag = EffectiveMag(W_PISTOL, p.weapons[W_PISTOL]);
    p.grenades = 2;
    p.alive = true;
}

// Vector direccion a partir de los angulos (coordenadas esfericas)
static Vector3 DirFromAngles(float yaw, float pitch) {
    return {sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch)};
}
Vector3 PlayerForward(const Player& p) { return DirFromAngles(p.yaw, p.pitch + p.recoilAngle); }
Vector3 PlayerEye(const Player& p) {
    float bob = sinf(p.bobPhase * 2) * 0.045f * p.bobAmount;
    return {p.pos.x, p.pos.y + 1.65f - 0.6f * p.crouchT + bob - p.landKick, p.pos.z};
}

float CurrentFov() {
    const Player& p = G.player;
    float base = S.fov;
    float ads = WEAPONS[p.current].adsFov * (S.fov / 78.0f);
    if (p.current == W_SNIPER) ads = WEAPONS[p.current].adsFov;
    return Lerp(base, ads, p.aimT);
}

Camera3D GetPlayerCamera(const Player& p) {
    Camera3D c = {};
    Vector3 eye = PlayerEye(p);
    // temblor de camara proporcional a trauma^2
    float s = p.shake * p.shake;
    float t = (float)GetTime();
    float yawJ = p.recoilYaw + s * 0.05f * sinf(t * 47.0f);
    float pitJ = s * 0.05f * sinf(t * 53.0f + 1.3f);
    Vector3 f = DirFromAngles(p.yaw + yawJ, p.pitch + p.recoilAngle + pitJ);
    c.position = eye;
    c.target = Vector3Add(eye, f);
    c.up = {sinf(t * 31.0f) * s * 0.03f, 1, 0};
    c.fovy = CurrentFov();
    c.projection = CAMERA_PERSPECTIVE;
    return c;
}

void DamagePlayer(float dmg, Vector3 from) {
    Player& p = G.player;
    if (!p.alive) return;
    p.health -= dmg;
    p.hurtFlash = 1.0f;
    p.regenDelay = 4.0f;
    p.lastHurtFrom = from;
    p.hurtDirTimer = 1.3f;
    p.shake = fminf(1.0f, p.shake + 0.35f);
    PlaySfx1(A.sHurt, 0.6f, Frand(0.9f, 1.1f));
    if (p.health <= 0) {
        p.health = 0;
        p.alive = false;
    }
}

Vector3 MuzzlePosition() {
    const Player& p = G.player;
    Camera3D c = GetPlayerCamera(p);
    Vector3 F = Vector3Normalize(Vector3Subtract(c.target, c.position));
    Vector3 R = Vector3Normalize(Vector3CrossProduct(F, {0, 1, 0}));
    Vector3 U = Vector3CrossProduct(R, F);
    const WeaponDef& w = WEAPONS[p.current];
    float ox = w.viewOffset.x * (1 - p.aimT), oy = w.viewOffset.y - p.aimT * 0.08f;
    return Vector3Add(c.position, Vector3Add(Vector3Scale(R, ox), Vector3Add(Vector3Scale(U, -oy + 0.06f), Vector3Scale(F, w.viewOffset.z + 0.35f))));
}

// ---------------------------------------------------------------------
//  Disparo: cada perdigon es un rayo R(t) = O + t·D con D perturbado
//  dentro de un cono (dispersion). Se busca el primer impacto.
// ---------------------------------------------------------------------
static void Fire() {
    Player& p = G.player;
    WeaponState& ws = p.weapons[p.current];
    const WeaponDef& w = WEAPONS[p.current];
    ws.mag--;
    p.fireCooldown = 1.0f / w.fireRate;
    G.stats.shots++;

    Camera3D cam = GetPlayerCamera(p);
    Vector3 eye = cam.position;
    Vector3 F = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 R = Vector3Normalize(Vector3CrossProduct(F, {0, 1, 0}));
    Vector3 U = Vector3CrossProduct(R, F);
    Vector3 muzzle = MuzzlePosition();

    float hspeed = Vector3Length(Flat(p.vel));
    float baseSpread = EffectiveSpread(p.current, ws) * (1.0f - 0.4f * p.crouchT);   // agachado = mas estable
    float spread = baseSpread * (1.0f - 0.8f * p.aimT) + hspeed * 0.004f + (p.onGround ? 0 : 0.04f) + p.spreadBonus;
    if (p.current == W_SNIPER && p.aimT > 0.9f) spread = 0.0008f;
    if (p.current == W_SHOTGUN) spread = baseSpread * (1.0f - 0.35f * p.aimT);

    float dmg = EffectiveDamage(p.current, ws);
    bool anyHit = false;
    std::vector<EnemyHit> hits;
    std::vector<int> killedNow;
    for (int k = 0; k < w.pellets; k++) {
        float ang = Frand(0, 2 * PI), rad = spread * sqrtf(Frand(0, 1));
        Vector3 dir = Vector3Normalize(Vector3Add(F, Vector3Add(Vector3Scale(R, cosf(ang) * rad), Vector3Scale(U, sinf(ang) * rad))));
        Ray ray = {eye, dir};
        Vector3 n = {0, 1, 0};
        float wallDist = RaycastWorld(G.level, ray, 150.0f, &n);
        hits.clear();
        RaycastEnemies(ray, wallDist, hits);
        int pen = w.penetration;
        float endDist = wallDist;
        bool stopped = false;
        for (auto& h : hits) {
            if (pen <= 0) { stopped = true; break; }
            Enemy& e = G.enemies[h.index];
            float d = dmg * (h.head ? 2.5f : 1.0f);
            if (p.current == W_SHOTGUN) d *= Clamp(1.0f - (h.dist - 6.0f) / 18.0f, 0.25f, 1.0f);  // caida por distancia
            float before = e.hp;
            bool killed = DamageEnemy(e, d, Vector3Scale(dir, w.impulse), h.head);
            if (before > 0) {
                anyHit = true;
                p.hitMarker = 0.18f;
                p.hitMarkerHead = h.head;
                SpawnParticles(PK_BLOOD, h.point, h.head ? 10 : 6, Vector3Scale(dir, 3.0f), 2.5f);
                if (killed) killedNow.push_back(h.index);
            }
            pen--;
            endDist = h.dist;
        }
        if (!stopped && pen > 0) endDist = wallDist;
        Vector3 end = Vector3Add(eye, Vector3Scale(dir, endDist));
        if (endDist >= wallDist - 0.01f && wallDist < 150.0f) {
            Vector3 hp = Vector3Add(end, Vector3Scale(n, 0.03f));
            SpawnParticles(PK_DUST, hp, 5, Vector3Scale(n, 2.0f), 1.5f);
            SpawnParticles(PK_SPARK, hp, 3, Vector3Scale(n, 4.0f), 3.0f);
        }
        if (k < 4) AddTracer(muzzle, end, Color{255, 230, 160, 255});
    }
    if (anyHit) {
        G.stats.hits++;
        AddFichas(5, {0, 0, 0});
        if (p.hitMarkerHead) PlaySfx1(A.sHeadshot, 0.5f);
        else PlaySfx(A.sHit, 3, 0.35f);
    }

    // retroceso: impulso angular sobre un resorte amortiguado
    float kick = EffectiveRecoil(p.current, ws) * (1.0f - 0.45f * p.aimT) * (1.0f - 0.3f * p.crouchT);
    p.recoilVel += kick * 28.0f;
    p.pitch += kick * 0.25f;                       // parte permanente (hay que compensar)
    p.recoilYaw += Frand(-1, 1) * kick * 0.25f;
    p.spreadBonus = fminf(0.06f, p.spreadBonus + kick * 0.15f);
    p.shake = fminf(1.0f, p.shake + kick * 1.6f);
    p.muzzleTimer = 0.06f;
    AddTempLight(muzzle, w.flash, 2.2f, 7.0f, 0.06f);
    SpawnShell(muzzle, R, U);
    switch (p.current) {
        case W_PISTOL: PlaySfx(A.sPistol, 4, 0.4f); break;
        case W_SHOTGUN: PlaySfx(A.sShotgun, 3, 0.5f); break;
        case W_RIFLE: PlaySfx(A.sRifle, 5, 0.32f); break;
        default: PlaySfx(A.sSniper, 2, 0.55f); break;
    }
}

static void StartReload() {
    Player& p = G.player;
    WeaponState& ws = p.weapons[p.current];
    if (p.reloadTimer > 0 || ws.reserve <= 0 || ws.mag >= EffectiveMag(p.current, ws)) return;
    p.reloadTimer = EffectiveReload(p.current, ws);
    PlaySfx1(A.sReload, 0.4f);
}

static void SwitchTo(int w) {
    Player& p = G.player;
    if (w == p.current || !p.weapons[w].owned) return;
    p.current = w;
    p.switchTimer = 0.35f;
    p.reloadTimer = 0;
    PlaySfx1(A.sSwitch, 0.4f, 1.3f);
}

void UpdatePlayer(float dt) {
    Player& p = G.player;
    Level& L = G.level;

    // ---- Mirada (raton): angulos de Euler yaw / pitch ----
    if (G.ignoreMouse > 0) G.ignoreMouse--;
    if (p.alive && G.ignoreMouse == 0) {
        Vector2 md = GetMouseDelta();
        float sens = 0.0024f * S.sensitivity * (CurrentFov() / S.fov);
        p.yaw -= md.x * sens;
        p.pitch -= md.y * sens * (S.invertY ? -1.0f : 1.0f);
    }
    p.pitch = Clamp(p.pitch, -1.45f, 1.45f);

    // ---- Movimiento: v se acerca a la velocidad deseada (aceleracion) ----
    Vector3 fwd = {sinf(p.yaw), 0, cosf(p.yaw)};
    Vector3 right = {-cosf(p.yaw), 0, sinf(p.yaw)};
    Vector3 wish = {0, 0, 0};
    if (p.alive) {
        if (IsKeyDown(KEY_W)) wish = Vector3Add(wish, fwd);
        if (IsKeyDown(KEY_S)) wish = Vector3Subtract(wish, fwd);
        if (IsKeyDown(KEY_D)) wish = Vector3Add(wish, right);
        if (IsKeyDown(KEY_A)) wish = Vector3Subtract(wish, right);
    }
    if (G.autoRun) { wish = fwd; p.yaw += dt * 0.5f; }   // modo de medicion: corre en circulos
    bool moving = Vector3LengthSqr(wish) > 0.01f;
    if (moving) wish = Vector3Normalize(wish);  // vector unitario: misma rapidez en diagonal
    // Agacharse: mantener Ctrl, o C para alternar
    if (p.alive && IsKeyPressed(KEY_C)) p.crouchToggle = !p.crouchToggle;
    bool crouch = p.alive && (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) || p.crouchToggle);
    p.crouchT = Approach(p.crouchT, crouch ? 1.0f : 0.0f, dt * 6.0f);
    bool sprint = (IsKeyDown(KEY_LEFT_SHIFT) || G.autoRun) && moving && p.aimT < 0.3f && !crouch;
    if (sprint) p.crouchToggle = false;
    float speed = sprint ? 7.2f : 4.6f;
    speed *= 1.0f - 0.45f * p.aimT;
    speed *= 1.0f - 0.5f * p.crouchT;     // agachado: la mitad de rapido
    Vector3 target = Vector3Scale(wish, speed);
    float accel = p.onGround ? 12.0f : 2.0f;   // menos control en el aire
    float k = 1.0f - expf(-accel * dt);
    p.vel.x += (target.x - p.vel.x) * k;
    p.vel.z += (target.z - p.vel.z) * k;

    // ---- Gravedad y salto (2a ley de Newton: a = -g) ----
    if (p.alive && IsKeyPressed(KEY_SPACE) && p.onGround && p.crouchT < 0.5f) {
        p.vel.y = 4.6f;   // altura maxima h = v^2 / 2g ~ 1.08 m
        p.onGround = false;
    }
    p.vel.y -= GRAVITY * dt;
    p.pos = Vector3Add(p.pos, Vector3Scale(p.vel, dt));
    if (p.pos.y <= 0) {
        if (!p.onGround && p.vel.y < -3.0f) {
            p.landKick = fminf(0.25f, -p.vel.y * 0.03f);
            PlaySfx(A.sStep, 4, 0.3f, 0.1f);
        }
        p.pos.y = 0;
        p.vel.y = 0;
        p.onGround = true;
    }
    p.landKick = Approach(p.landKick, 0, dt * 0.8f);

    // ---- Colision con el escenario: se elimina la componente normal de v ----
    Vector3 n;
    if (ResolveCircleVsWorld(L, p.pos, 0.4f, 1.8f, &n)) {
        float vn = Vector3DotProduct(p.vel, n);
        if (vn < 0) p.vel = Vector3Subtract(p.vel, Vector3Scale(n, vn));   // deslizar
    }
    // colision con enemigos (circulo vs circulo)
    for (auto& e : G.enemies) {
        if (e.state == EN_DYING || e.state == EN_DEAD || e.state == EN_RISING || e.type == E_GHOST) continue;
        float r = ENEMY_DEFS[e.type].radius + 0.4f;
        Vector3 d = Flat(Vector3Subtract(p.pos, e.pos));
        float len = Vector3Length(d);
        if (len < r && len > 0.001f) p.pos = Vector3Add(p.pos, Vector3Scale(d, (r - len) / len));
    }

    // ---- Balanceo de la camara y pasos ----
    float hs = Vector3Length(Flat(p.vel));
    float prevPhase = p.bobPhase;
    if (p.onGround) p.bobPhase += hs * dt * 1.55f;
    p.bobAmount = Approach(p.bobAmount, p.onGround ? fminf(1.0f, hs / 4.6f) : 0.0f, dt * 4);
    if (p.onGround && hs > 1.0f && floorf(prevPhase / PI) != floorf(p.bobPhase / PI)) PlaySfx(A.sStep, 4, sprint ? 0.2f : 0.12f, 0.15f);

    // ---- Salud: SIN regeneracion automatica (se recupera al superar una oleada o con botiquin) ----
    p.hurtFlash = Approach(p.hurtFlash, 0, dt * 1.8f);
    p.hurtDirTimer -= dt;
    p.hitMarker -= dt;
    p.shake = Approach(p.shake, 0, dt * 1.6f);
    p.muzzleTimer -= dt;

    // ---- Retroceso: resorte amortiguado  θ'' = -kθ - cθ' ----
    float kSpring = 170.0f, cDamp = 20.0f;
    float acc = -kSpring * p.recoilAngle - cDamp * p.recoilVel;
    p.recoilVel += acc * dt;
    p.recoilAngle += p.recoilVel * dt;
    p.recoilYaw = Approach(p.recoilYaw, 0, dt * 0.3f);
    p.spreadBonus = Approach(p.spreadBonus, 0, dt * 0.12f);

    // balanceo del arma (sway) segun el movimiento del raton
    Vector2 md = GetMouseDelta();
    p.swayX = Lerp(p.swayX, Clamp(-md.x * 0.0009f, -0.04f, 0.04f), 1 - expf(-10 * dt));
    p.swayY = Lerp(p.swayY, Clamp(md.y * 0.0009f, -0.04f, 0.04f), 1 - expf(-10 * dt));

    if (!p.alive) return;

    // ---- Armas ----
    WeaponState& ws = p.weapons[p.current];
    const WeaponDef& w = WEAPONS[p.current];
    p.fireCooldown -= dt;
    p.switchTimer -= dt;
    bool aiming = IsMouseButtonDown(MOUSE_BUTTON_RIGHT) && p.reloadTimer <= 0 && p.grenadeHold <= 0;
    p.aimT = Approach(p.aimT, aiming ? 1.0f : 0.0f, dt * 6.0f);

    if (p.reloadTimer > 0) {
        p.reloadTimer -= dt;
        if (p.reloadTimer <= 0) {
            int need = EffectiveMag(p.current, ws) - ws.mag;
            int take = need < ws.reserve ? need : ws.reserve;
            ws.mag += take;
            ws.reserve -= take;
            p.reloadTimer = 0;
        }
    }
    for (int i = 0; i < W_COUNT; i++)
        if (IsKeyPressed(KEY_ONE + i)) SwitchTo(i);
    float wheel = GetMouseWheelMove();
    if (wheel != 0) {
        int dir = wheel > 0 ? -1 : 1;
        int c = p.current;
        for (int i = 0; i < W_COUNT; i++) {
            c = (c + dir + W_COUNT) % W_COUNT;
            if (p.weapons[c].owned) { SwitchTo(c); break; }
        }
    }
    if (IsKeyPressed(KEY_R)) StartReload();

    bool trigger = w.automatic ? IsMouseButtonDown(MOUSE_BUTTON_LEFT) : IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    if (trigger && p.switchTimer <= 0 && p.reloadTimer <= 0 && p.fireCooldown <= 0 && p.grenadeHold <= 0) {
        if (ws.mag > 0) Fire();
        else {
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) PlaySfx1(A.sEmpty, 0.35f);
            StartReload();
            p.fireCooldown = 0.25f;
        }
    }
    if (ws.mag == 0 && ws.reserve > 0 && p.reloadTimer <= 0 && p.fireCooldown <= 0) StartReload();

    // ---- Granadas: mantener G para apuntar (muestra la parabola), soltar para lanzar ----
    if (IsKeyDown(KEY_G) && p.grenades > 0 && p.reloadTimer <= 0) p.grenadeHold += dt;
    else if (p.grenadeHold > 0) {
        if (p.grenades > 0) {
            Camera3D cam = GetPlayerCamera(p);
            Vector3 F = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
            Vector3 R = Vector3Normalize(Vector3CrossProduct(F, {0, 1, 0}));
            Vector3 from = Vector3Add(cam.position, Vector3Add(Vector3Scale(F, 0.5f), Vector3Scale(R, 0.25f)));
            Vector3 v = Vector3Add(Vector3Scale(F, 13.0f), Vector3Add(V3(0, 3.0f, 0), Flat(p.vel)));
            ThrowGrenade(from, v);
            p.grenades--;
            PlaySfx1(A.sThrow, 0.45f);
        }
        p.grenadeHold = 0;
    }
}

// Prediccion de la trayectoria de la granada (misma integracion que la real)
void DrawGrenadeArc() {
    Player& p = G.player;
    if (p.grenadeHold <= 0 || !p.alive) return;
    Camera3D cam = GetPlayerCamera(p);
    Vector3 F = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 R = Vector3Normalize(Vector3CrossProduct(F, {0, 1, 0}));
    Vector3 pos = Vector3Add(cam.position, Vector3Add(Vector3Scale(F, 0.5f), Vector3Scale(R, 0.25f)));
    Vector3 vel = Vector3Add(Vector3Scale(F, 13.0f), Vector3Add(V3(0, 3.0f, 0), Flat(p.vel)));
    Vector3 prev = pos;
    float dt = 1.0f / 60.0f;
    for (int i = 0; i < 120; i++) {   // 2 s = tiempo de la mecha
        StepGrenade(pos, vel, dt);
        if (i % 2 == 0) {
            float a = 1.0f - i / 120.0f;
            DrawLine3D(prev, pos, ColorAlpha(Color{255, 220, 90, 255}, 0.4f + 0.6f * a));
            prev = pos;
        }
    }
    DrawCircle3D({pos.x, 0.05f, pos.z}, 6.5f, {1, 0, 0}, 90, ColorAlpha(RED, 0.6f));
    DrawSphere(pos, 0.15f, ORANGE);
}

// ---------------------------------------------------------------------
//  Modelo del arma en primera persona.
//  Se construye una base ortonormal (derecha, arriba, adelante) desde
//  la camara y se escribe directamente como matriz de rotacion.
// ---------------------------------------------------------------------
void DrawViewModel(const Camera3D& cam, float time) {
    Player& p = G.player;
    if (!p.alive) return;
    if (p.current == W_SNIPER && p.aimT > 0.85f) return;   // mira telescopica en el HUD
    const WeaponDef& w = WEAPONS[p.current];
    const WeaponState& ws = p.weapons[p.current];
    Model* m = GetModel(w.model);

    Vector3 F = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 R = Vector3Normalize(Vector3CrossProduct(F, cam.up));
    Vector3 U = Vector3CrossProduct(R, F);

    float bobX = cosf(p.bobPhase) * 0.012f * p.bobAmount * (1 - p.aimT);
    float bobY = fabsf(sinf(p.bobPhase)) * 0.014f * p.bobAmount * (1 - p.aimT);
    float idle = sinf(time * 1.6f) * 0.004f;
    float reloadT = 0;
    if (p.reloadTimer > 0) reloadT = sinf((1.0f - p.reloadTimer / EffectiveReload(p.current, ws)) * PI);
    float sw = p.switchTimer > 0 ? p.switchTimer / 0.35f : 0;
    float throwDip = p.grenadeHold > 0 ? fminf(1.0f, p.grenadeHold * 5) : 0;

    float ox = w.viewOffset.x * (1 - p.aimT) + bobX + p.swayX;
    float oy = Lerp(w.viewOffset.y, 0.105f, p.aimT) - bobY + idle - p.swayY + reloadT * 0.10f + sw * 0.35f + throwDip * 0.3f;
    float oz = w.viewOffset.z - p.recoilAngle * 0.6f;

    Vector3 pos = Vector3Add(cam.position, Vector3Add(Vector3Scale(R, ox), Vector3Add(Vector3Scale(U, -oy), Vector3Scale(F, oz))));

    // rotaciones locales: inclinacion por recarga y patada del retroceso
    // (los modelos de armas tienen el canon hacia -Z: se giran 180° en Y)
    Matrix local = MatrixMultiply(MatrixRotateY(PI), MatrixMultiply(MatrixRotateZ(reloadT * 0.7f), MatrixRotateX(-p.recoilAngle * 2.2f - reloadT * 0.3f)));
    float s = w.viewScale;
    Matrix basis = {
        -R.x * s, U.x * s, F.x * s, pos.x,
        -R.y * s, U.y * s, F.y * s, pos.y,
        -R.z * s, U.z * s, F.z * s, pos.z,
        0, 0, 0, 1};
    Matrix M = MatrixMultiply(local, basis);
    // el arma se ve mas dorada cuantas mas mejoras tiene (0..12)
    float upk = UpgradeTotal(ws) / (float)(UP_COUNT * UP_MAX);
    Color tint = ColorLerp(WHITE, Color{255, 190, 110, 255}, upk);
    if (upk > 0) SetLitEmissive(0.2f * upk);
    for (int i = 0; i < m->meshCount; i++) {
        Material& mat = m->materials[m->meshMaterial[i]];
        Color old = mat.maps[MATERIAL_MAP_DIFFUSE].color;
        mat.maps[MATERIAL_MAP_DIFFUSE].color = tint;
        DrawMesh(m->meshes[i], mat, MatrixMultiply(m->transform, M));
        mat.maps[MATERIAL_MAP_DIFFUSE].color = old;
    }
    SetLitEmissive(0.0f);

    // fogonazo
    if (p.muzzleTimer > 0) {
        Vector3 mz = MuzzlePosition();
        rlDisableDepthTest();
        DrawSphere(mz, 0.06f + 0.04f * Frand(0, 1), ColorAlpha(w.flash, 0.9f));
        DrawSphere(mz, 0.11f, ColorAlpha(Color{255, 240, 200, 255}, 0.35f));
        rlEnableDepthTest();
    }
    // granada en la mano izquierda mientras se apunta
    if (p.grenadeHold > 0) {
        Model* gm = GetModel("blaster/grenade-a");
        Vector3 gp = Vector3Add(cam.position, Vector3Add(Vector3Scale(R, -0.22f), Vector3Add(Vector3Scale(U, -0.2f), Vector3Scale(F, 0.45f))));
        DrawModel(*gm, gp, 0.9f, WHITE);
    }
}
