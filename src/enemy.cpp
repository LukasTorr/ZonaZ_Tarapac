// =====================================================================
//  enemy.cpp - Mutantes: IA de persecucion (vectores + campo de flujo),
//  fuerzas (F = m·a), impulsos, animacion por piezas (rotaciones),
//  caida como barra rigida, el jefe y los proyectiles balisticos.
// =====================================================================
#include "game.h"
#include <cmath>
#include <algorithm>

//                    nombre           modelo                 escala  vida  vel   dano  masa  radio  premio  tinte
const EnemyDef ENEMY_DEFS[E_TYPE_COUNT] = {
    {"Caminante",  "character-zombie",   2.1f, 100,  1.7f, 14, 70,  0.38f, 40,   Color{255, 255, 255, 255}},
    {"Corredor",   "character-skeleton", 2.0f, 70,   3.7f, 9,  50,  0.34f, 50,   Color{255, 235, 215, 255}},
    {"Tanque",     "character-keeper",   2.8f, 480,  1.25f, 30, 180, 0.55f, 120, Color{170, 210, 150, 255}},
    {"Anima",      "character-ghost",    2.2f, 75,   2.7f, 11, 20,  0.35f, 60,   Color{180, 230, 255, 255}},
    {"El Capataz", "character-vampire",  4.6f, 6500, 1.55f, 38, 900, 0.95f, 2500, Color{255, 210, 210, 255}},
};
// Fuerza maxima de "caminar" de cada tipo (N). a = F / m
static const float STEER_FORCE[E_TYPE_COUNT] = {620, 560, 1000, 160, 5200};

static float WrapAngle(float a) {
    while (a > PI) a -= 2 * PI;
    while (a < -PI) a += 2 * PI;
    return a;
}

void SpawnEnemy(EnemyType t, Vector3 pos, float hpMul, float speedMul) {
    Enemy e = {};
    e.type = t;
    e.state = EN_RISING;
    e.pos = {pos.x, t == E_GHOST ? 0.4f : -1.9f, pos.z};
    e.maxHp = e.hp = ENEMY_DEFS[t].hp * hpMul;
    e.speedMul = speedMul * Frand(0.9f, 1.12f);
    Vector3 d = Vector3Subtract(G.player.pos, pos);
    e.yaw = atan2f(d.x, d.z);
    e.groanTimer = Frand(1.0f, 5.0f);
    e.animT = Frand(0, 6);
    e.throwCd = 3.5f;
    e.summonCd = 10.0f;
    e.phase = 1;
    e.zig = Frand(0, 6);
    e.lastPos = pos;
    for (auto& o : G.enemies)
        if (o.state == EN_DEAD) { o = e; return; }
    // capacidad reservada en GameInit: push_back nunca realoja (las referencias siguen validas)
    if (G.enemies.size() < G.enemies.capacity()) G.enemies.push_back(e);
}

// ---------------------------------------------------------------------
//  Volumenes de impacto: caja (cuerpo) y esfera (cabeza)
// ---------------------------------------------------------------------
BoundingBox EnemyBodyBox(const Enemy& e) {
    float s = ENEMY_DEFS[e.type].scale;
    float hw = 0.17f * s;
    float y0 = e.pos.y + (e.type == E_GHOST ? 0.11f * s : 0.0f);
    return {{e.pos.x - hw, y0, e.pos.z - hw}, {e.pos.x + hw, e.pos.y + 0.47f * s, e.pos.z + hw}};
}
Vector3 EnemyHeadCenter(const Enemy& e, float* radius) {
    float s = ENEMY_DEFS[e.type].scale;
    if (radius) *radius = (e.type == E_GHOST ? 0.24f : 0.21f) * s;
    return {e.pos.x, e.pos.y + (e.type == E_GHOST ? 0.52f : 0.65f) * s, e.pos.z};
}

void RaycastEnemies(Ray ray, float maxDist, std::vector<EnemyHit>& out) {
    for (int i = 0; i < (int)G.enemies.size(); i++) {
        const Enemy& e = G.enemies[i];
        if (e.state == EN_DYING || e.state == EN_DEAD) continue;
        float r;
        Vector3 hc = EnemyHeadCenter(e, &r);
        RayCollision ch = GetRayCollisionSphere(ray, hc, r);
        RayCollision cb = GetRayCollisionBox(ray, EnemyBodyBox(e));
        bool head = ch.hit && ch.distance < maxDist && (!cb.hit || ch.distance <= cb.distance + 0.3f);
        if (head) out.push_back({i, ch.distance, true, ch.point});
        else if (cb.hit && cb.distance < maxDist) out.push_back({i, cb.distance, false, cb.point});
    }
    std::sort(out.begin(), out.end(), [](const EnemyHit& a, const EnemyHit& b) { return a.dist < b.dist; });
}

// ---------------------------------------------------------------------
//  Dano + impulso.  J = F·Δt  =>  Δv = J / m
// ---------------------------------------------------------------------
bool DamageEnemy(Enemy& e, float dmg, Vector3 impulse, bool headshot) {
    if (e.state == EN_DYING || e.state == EN_DEAD || e.hp <= 0) return false;
    const EnemyDef& d = ENEMY_DEFS[e.type];
    e.hp -= dmg;
    e.hitFlash = 0.12f;
    Vector3 dv = Vector3Scale(Flat(impulse), 1.0f / d.mass);
    if (e.state != EN_RISING) e.vel = Vector3Add(e.vel, dv);
    G.lastImpulse = Vector3Length(impulse);
    G.lastImpulseVec = dv;
    if (e.type != E_BOSS) AddFloatText(EnemyHeadCenter(e, nullptr), TextFormat("%d", (int)dmg), headshot ? Color{255, 220, 80, 255} : WHITE, headshot ? 24.0f : 18.0f);
    if (e.hp > 0) return false;

    // ---- muerte ----
    e.state = EN_DYING;
    e.timer = 0;
    float L = d.scale * 0.85f;
    // velocidad angular inicial a partir del impulso: ω0 = Δv / (L/2)
    e.fallOmega = Clamp(Vector3Length(dv) / (L * 0.5f), 0.4f, 3.5f);
    Vector3 facing = {sinf(e.yaw), 0, cosf(e.yaw)};
    e.fallDir = Vector3DotProduct(facing, impulse) > 0 ? 1.0f : -1.0f;
    e.fallAngle = 0.03f;
    G.lastFallOmega = e.fallOmega;
    int reward = (int)(d.reward * (headshot ? 1.5f : 1.0f));
    AddFichas(reward, EnemyHeadCenter(e, nullptr));
    G.stats.kills++;
    if (headshot) G.stats.headshots++;
    PlaySfx1(A.sKill, 0.4f, Frand(0.8f, 1.1f));
    if (e.type == E_GHOST) {
        SpawnParticles(PK_GHOST, Vector3Add(e.pos, {0, 1.2f, 0}), 30, {0, 1.5f, 0}, 2.5f);
        e.state = EN_DEAD;
    }
    if (e.type == E_BOSS) {
        Explode(Vector3Add(e.pos, {0, 2.0f, 0}), 0.1f, 0, false);
        SpawnParticles(PK_BLOOD, Vector3Add(e.pos, {0, 3.0f, 0}), 80, {0, 4, 0}, 6);
        ShowMessage("EL CAPATAZ HA CAIDO", "El gas se disipa...", Color{255, 210, 120, 255}, 4.0f);
        // el resto de los mutantes cae con el
        for (auto& o : G.enemies)
            if (&o != &e && o.state != EN_DEAD && o.state != EN_DYING) {
                o.hp = 0;
                o.state = EN_DYING;
                o.fallOmega = 1.0f;
                o.fallDir = -1;
                o.fallAngle = 0.03f;
                o.timer = 0;
                if (o.type == E_GHOST) o.state = EN_DEAD;
            }
    }
    return true;
}

// ---------------------------------------------------------------------
//  Tiro parabolico: angulo para alcanzar (x, y) con rapidez v
//  tan θ = (v² - √(v⁴ - g(g·x² + 2·y·v²))) / (g·x)   (trayectoria baja)
// ---------------------------------------------------------------------
bool SolveBallisticArc(Vector3 from, Vector3 to, float v, Vector3* out) {
    Vector3 d = Vector3Subtract(to, from);
    float x = sqrtf(d.x * d.x + d.z * d.z);
    float y = d.y;
    float g = GRAVITY;
    float disc = v * v * v * v - g * (g * x * x + 2 * y * v * v);
    if (disc < 0 || x < 0.01f) return false;
    float theta = atanf((v * v - sqrtf(disc)) / (g * x));
    Vector3 dir = {d.x / x, 0, d.z / x};
    *out = {dir.x * v * cosf(theta), v * sinf(theta), dir.z * v * cosf(theta)};
    return true;
}

static void BossThrow(Enemy& e) {
    Player& p = G.player;
    float s = ENEMY_DEFS[e.type].scale;
    Vector3 hand = Vector3Add(e.pos, {sinf(e.yaw) * 0.6f, 0.5f * s, cosf(e.yaw) * 0.6f});
    float speed = 19.0f;
    float dist = Vector3Distance(Flat(hand), Flat(p.pos));
    float tEst = dist / (speed * 0.85f);
    Vector3 target = Vector3Add(p.pos, Vector3Scale(Flat(p.vel), tEst * 0.8f));  // se anticipa al jugador
    target.y = 1.0f;
    Vector3 v;
    if (!SolveBallisticArc(hand, target, speed, &v)) {
        Vector3 d = Vector3Normalize(Flat(Vector3Subtract(target, hand)));
        v = {d.x * speed * 0.707f, speed * 0.707f, d.z * speed * 0.707f};
    }
    Projectile pr = {};
    pr.pos = hand;
    pr.vel = v;
    pr.spinAxis = Vector3Normalize({Frand(-1, 1), Frand(-1, 1), Frand(-1, 1)});
    pr.omega = Frand(4, 9);
    pr.grenade = false;
    pr.alive = true;
    pr.life = 6;
    G.projectiles.push_back(pr);
    PlaySfxAt(&A.sThrow, 1, hand, 0.8f, 0.6f, 0.0f, 50.0f);
}

// ---------------------------------------------------------------------
static float gGroanCooldown = 0;   // limita los gemidos simultaneos (todos los enemigos)

void UpdateEnemies(float dt) {
    gGroanCooldown -= dt;
    Level& L = G.level;
    Player& p = G.player;
    L.flowTimer -= dt;
    if (L.flowTimer <= 0) {
        UpdateFlowField(L, p.pos);
        L.flowTimer = 0.25f;
    }
    int n = (int)G.enemies.size();
    for (int i = 0; i < n; i++) {
        Enemy& e = G.enemies[i];
        if (e.state == EN_DEAD) continue;
        const EnemyDef& d = ENEMY_DEFS[e.type];
        e.hitFlash -= dt;
        e.timer += dt;

        if (e.state == EN_RISING) {
            float riseT = e.type == E_GHOST ? 0.8f : 1.3f;
            if (e.type != E_GHOST) {
                e.pos.y = -1.9f * (1.0f - e.timer / riseT);
                if (GetRandomValue(0, 3) == 0) SpawnParticles(PK_DIRT, {e.pos.x, 0.1f, e.pos.z}, 1, {0, 2.5f, 0}, 1.5f);
            }
            if (e.timer >= riseT) {
                e.state = EN_CHASE;
                if (e.type != E_GHOST) e.pos.y = 0;
                if (e.type == E_BOSS) {
                    PlayEnemyVoice(i, true, 1.0f, 1.0f);
                    ApplyCameraShake(0.8f);
                }
            }
            continue;
        }

        if (e.state == EN_DYING) {
            // Barra rigida que cae pivotando en su base:  α = (3g / 2L)·sin θ
            float Lb = d.scale * 0.85f;
            if (e.fallAngle < PI / 2) {
                float alpha = (3.0f * GRAVITY / (2.0f * Lb)) * sinf(e.fallAngle);
                e.fallOmega += alpha * dt;
                e.fallAngle += e.fallOmega * dt;
                if (e.fallAngle >= PI / 2) {
                    e.fallAngle = PI / 2;
                    SpawnParticles(PK_DUST, Vector3Add(e.pos, {sinf(e.yaw) * e.fallDir * Lb * 0.6f, 0.1f, cosf(e.yaw) * e.fallDir * Lb * 0.6f}), 10, {0, 1.0f, 0}, 2.0f);
                    if (e.type == E_BOSS) ApplyCameraShake(1.0f);
                }
            }
            e.vel = Vector3Scale(e.vel, expf(-4.0f * dt));   // friccion con el suelo
            e.pos = Vector3Add(e.pos, Vector3Scale(e.vel, dt));
            if (e.timer > 2.5f) e.pos.y -= 0.4f * dt;           // se hunde en la tierra
            if (e.timer > 5.0f) e.state = EN_DEAD;
            continue;
        }

        // ---- Persecucion ----
        Vector3 toP = Flat(Vector3Subtract(p.pos, e.pos));
        float dist = Vector3Length(toP);
        Vector3 dirP = dist > 0.001f ? Vector3Scale(toP, 1.0f / dist) : Vector3{0, 0, 1};
        Vector3 dir = dirP;
        if (e.type != E_GHOST && dist > 2.5f) {
            bool los = dist < 12.0f && LineOfSight(L, Vector3Add(e.pos, {0, 1, 0}), Vector3Add(p.pos, {0, 1, 0}));
            if (!los) {
                Vector3 f = FlowDirection(L, e.pos);
                if (Vector3LengthSqr(f) > 0.1f) dir = f;
            }
        }
        float speed = d.speed * e.speedMul;
        if (e.type == E_BOSS && e.phase == 2) speed *= 1.35f;
        if (e.state == EN_ATTACK) speed *= 0.25f;
        if (!p.alive) speed *= 0.3f;
        Vector3 desired = Vector3Scale(dir, speed);

        if (e.type == E_GHOST) {  // zigzag: vector perpendicular (-z, x) modulado por un seno
            e.zig += dt * 2.6f;
            Vector3 perp = {-dir.z, 0, dir.x};
            desired = Vector3Add(desired, Vector3Scale(perp, sinf(e.zig) * 3.0f));
            e.pos.y = 0.35f + sinf(G.time * 2.2f + i) * 0.25f;
            if (GetRandomValue(0, 6) == 0) SpawnParticles(PK_GHOST, Vector3Add(e.pos, {Frand(-0.4f, 0.4f), Frand(0.4f, 1.4f), 0}), 1, {0, 0.6f, 0}, 0.4f);
        }

        // separacion entre enemigos (suma de vectores repulsivos 1/d)
        Vector3 sep = {0, 0, 0};
        for (int j = 0; j < n; j++) {
            if (j == i) continue;
            const Enemy& o = G.enemies[j];
            if (o.state == EN_DEAD || o.state == EN_DYING || o.state == EN_RISING) continue;
            Vector3 dd = Flat(Vector3Subtract(e.pos, o.pos));
            float rr = d.radius + ENEMY_DEFS[o.type].radius + 0.25f;
            float l2 = Vector3LengthSqr(dd);
            if (l2 < rr * rr && l2 > 1e-6f) {
                float l = sqrtf(l2);
                sep = Vector3Add(sep, Vector3Scale(dd, (rr - l) / (l * rr)));
            }
        }
        desired = Vector3Add(desired, Vector3Scale(sep, 2.5f));

        // Fuerza de direccion limitada: a = F / m
        Vector3 steer = Vector3Subtract(desired, Flat(e.vel));
        float maxA = STEER_FORCE[e.type] / d.mass;
        float sl = Vector3Length(steer);
        if (sl > maxA * dt) steer = Vector3Scale(steer, maxA * dt / sl);
        e.vel = Vector3Add(e.vel, steer);
        e.vel.y = 0;
        e.pos = Vector3Add(e.pos, Vector3Scale(e.vel, dt));
        if (e.type != E_GHOST) {
            Vector3 nrm;
            if (ResolveCircleVsWorld(L, e.pos, d.radius, 1.8f, &nrm)) {
                float vn = Vector3DotProduct(e.vel, nrm);
                if (vn < 0) e.vel = Vector3Subtract(e.vel, Vector3Scale(nrm, vn));
            }
        } else {
            float lim = L.halfSize - 1;
            e.pos.x = Clamp(e.pos.x, -lim, lim);
            e.pos.z = Clamp(e.pos.z, -lim, lim);
        }

        // Rotacion hacia el objetivo con velocidad angular maxima ω
        float targetYaw = atan2f(dirP.x, dirP.z);
        if (dist > 3.0f && Vector3LengthSqr(Flat(e.vel)) > 0.2f) targetYaw = atan2f(e.vel.x, e.vel.z);
        float diff = WrapAngle(targetYaw - e.yaw);
        float wmax = (e.type == E_BOSS ? 2.0f : 6.0f) * dt;
        e.yaw = WrapAngle(e.yaw + Clamp(diff, -wmax, wmax));
        e.animT += dt * (1.2f + Vector3Length(Flat(e.vel)) * 1.7f);

        // ---- Ataque cuerpo a cuerpo ----
        e.attackCd -= dt;
        float reach = d.radius + 0.4f + 0.75f;
        if (e.state == EN_CHASE && dist < reach && e.attackCd <= 0 && p.alive) {
            e.state = EN_ATTACK;
            e.timer = 0;
            e.attackHit = false;
            e.attackCd = e.type == E_RUNNER ? 0.9f : 1.4f;
        }
        if (e.state == EN_ATTACK) {
            if (e.timer > 0.38f && !e.attackHit) {
                e.attackHit = true;
                if (dist < reach + 0.4f) {
                    float dmgMul = 1.4f + 0.2f * G.levelIndex;   // dificultad: golpes mas fuertes
                    DamagePlayer(d.damage * dmgMul, e.pos);
                }
            }
            if (e.timer > 0.75f) e.state = EN_CHASE;
        }

        // ---- Jefe: fases, lanzamiento de rocas e invocaciones ----
        if (e.type == E_BOSS) {
            if (e.phase == 1 && e.hp < e.maxHp * 0.5f) {
                e.phase = 2;
                PlayEnemyVoice(i, true, 1.0f, 0.88f);
                ApplyCameraShake(1.0f);
                ShowMessage("¡EL CAPATAZ SE ENFURECE!", "Fase 2: lanza rocas mas rapido", Color{255, 90, 70, 255}, 3.0f);
            }
            e.throwCd -= dt;
            if (e.throwCd <= 0 && dist > 5.0f) {
                BossThrow(e);
                e.throwCd = e.phase == 2 ? 2.0f : 3.4f;
            }
            e.summonCd -= dt;
            if (e.summonCd <= 0) {
                int cnt = e.phase == 2 ? 3 : 2;
                for (int k = 0; k < cnt; k++) {
                    float a = Frand(0, 2 * PI);
                    Vector3 sp = {e.pos.x + cosf(a) * 3.5f, 0, e.pos.z + sinf(a) * 3.5f};
                    SpawnEnemy(GetRandomValue(0, 2) == 0 ? E_RUNNER : E_WALKER, sp, 1.6f, 1.1f);
                }
                e.summonCd = e.phase == 2 ? 9.0f : 14.0f;
                n = (int)G.enemies.size();
            }
        }

        // ---- Sonidos ----
        e.groanTimer -= dt;
        if (e.groanTimer <= 0) {
            e.groanTimer = Frand(4.0f, 9.0f);
            if (dist < 38 && gGroanCooldown <= 0) {
                gGroanCooldown = 0.7f;
                // cada tipo tiene sus propios clips; el Tanque usa los del zombie mas graves
                float pitch = e.type == E_TANK ? 0.75f : 1.0f;
                PlayEnemyVoice(i, false, 0.85f, pitch * Frand(0.95f, 1.05f));   // sale desde el mutante
            }
        }
    }
}

// ---------------------------------------------------------------------
//  Dibujo: cada parte se rota en torno a su pivote:
//  M = T(-pivote) · R · T(pivote) · Base
// ---------------------------------------------------------------------
static Matrix PartMatrix(const CharModel* c, int part, Matrix rot, Matrix base) {
    Vector3 pv = c->pivot[part];
    return MatrixMultiply(MatrixMultiply(MatrixMultiply(MatrixTranslate(-pv.x, -pv.y, -pv.z), rot), MatrixTranslate(pv.x, pv.y, pv.z)), base);
}

static void DrawCharacter(const Enemy& e) {
    const EnemyDef& d = ENEMY_DEFS[e.type];
    CharModel* c = GetChar(d.model);
    float s = d.scale;
    Matrix base = MatrixMultiply(MatrixMultiply(MatrixScale(s, s, s), MatrixRotateX(e.fallAngle * e.fallDir)), MatrixMultiply(MatrixRotateY(e.yaw), MatrixTranslate(e.pos.x, e.pos.y, e.pos.z)));

    float t = e.animT;
    float swing = sinf(t) * (e.type == E_RUNNER ? 0.85f : 0.6f);
    if (e.state == EN_DYING) swing *= 0.2f;
    float atk = 0;
    if (e.state == EN_ATTACK) {
        float k = e.timer / 0.38f;
        atk = k < 1 ? -0.9f * k : -0.9f + 2.1f * fminf(1.0f, (k - 1) * 2.5f);   // levantar y golpear
    }
    Matrix rots[PART_COUNT];
    rots[PART_LEG_L] = MatrixRotateX(swing);
    rots[PART_LEG_R] = MatrixRotateX(-swing);
    rots[PART_TORSO] = MatrixRotateZ(sinf(t * 0.5f) * 0.04f);
    float armBob = sinf(t * 0.9f) * 0.12f + atk;
    if (e.type == E_GHOST) {
        rots[PART_ARM_L] = MatrixRotateZ(0.3f + sinf(G.time * 3) * 0.3f);
        rots[PART_ARM_R] = MatrixRotateZ(-0.3f - sinf(G.time * 3) * 0.3f);
    } else {
        // brazos estirados hacia adelante (rotacion de 90° en Y) + oscilacion en X
        rots[PART_ARM_L] = MatrixMultiply(MatrixRotateY(-PI / 2 + 0.15f), MatrixRotateX(-0.15f + armBob));
        rots[PART_ARM_R] = MatrixMultiply(MatrixRotateY(PI / 2 - 0.15f), MatrixRotateX(-0.15f + armBob + sinf(t * 0.9f + 1.5f) * 0.1f));
    }
    rots[PART_HEAD] = MatrixMultiply(MatrixRotateZ(sinf(t * 0.7f) * 0.18f), MatrixRotateX(0.12f + (e.state == EN_ATTACK ? 0.2f : 0)));

    Color tint = d.tint;
    if (e.hitFlash > 0) tint = Color{255, 120, 110, 255};
    if (e.type == E_GHOST) tint.a = 170;
    if (e.type == E_BOSS && e.phase == 2) tint = ColorLerp(tint, Color{255, 120, 120, 255}, 0.5f + 0.5f * sinf(G.time * 8));
    if (e.type == E_GHOST || e.type == E_BOSS) SetLitEmissive(e.type == E_GHOST ? 0.6f : 0.12f);

    for (int i = 0; i < c->model.meshCount; i++) {
        int part = -1;
        for (int k = 0; k < PART_COUNT; k++) if (c->meshOf[k] == i) part = k;
        Matrix M = part >= 0 ? PartMatrix(c, part, rots[part], base) : base;
        Material& mat = c->model.materials[c->model.meshMaterial[i]];
        Color old = mat.maps[MATERIAL_MAP_DIFFUSE].color;
        mat.maps[MATERIAL_MAP_DIFFUSE].color = tint;
        DrawMesh(c->model.meshes[i], mat, MatrixMultiply(c->model.transform, M));
        mat.maps[MATERIAL_MAP_DIFFUSE].color = old;
    }
    SetLitEmissive(0.0f);
}

void DrawEnemies(const Camera3D& cam) {
    // primero opacos, luego fantasmas (transparencia)
    for (const Enemy& e : G.enemies)
        if (e.state != EN_DEAD && e.type != E_GHOST) DrawCharacter(e);
    for (const Enemy& e : G.enemies)
        if (e.state != EN_DEAD && e.type == E_GHOST) DrawCharacter(e);
}

void DrawEnemyShadows() {
    rlDisableDepthMask();
    for (const Enemy& e : G.enemies) {
        if (e.state == EN_DEAD || e.pos.y < -0.5f) continue;
        float r = ENEMY_DEFS[e.type].radius * 3.0f;
        if (e.state == EN_DYING) r *= 1.4f;
        DrawMesh(A.meshQuad, A.matBlob, MatrixMultiply(MatrixScale(r, 1, r), MatrixTranslate(e.pos.x, 0.03f, e.pos.z)));
    }
    for (const Projectile& p : G.projectiles) {
        if (!p.alive) continue;
        float r = 0.6f * Clamp(1.0f - p.pos.y / 10.0f, 0.2f, 1.0f);
        DrawMesh(A.meshQuad, A.matBlob, MatrixMultiply(MatrixScale(r, 1, r), MatrixTranslate(p.pos.x, 0.03f, p.pos.z)));
    }
    rlEnableDepthMask();
}

// Panel de fisica: vectores de velocidad, cajas de impacto
void DrawEnemyDebug() {
    for (const Enemy& e : G.enemies) {
        if (e.state == EN_DEAD) continue;
        DrawBoundingBox(EnemyBodyBox(e), e.state == EN_DYING ? GRAY : GREEN);
        float r;
        Vector3 hc = EnemyHeadCenter(e, &r);
        DrawSphereWires(hc, r, 6, 8, YELLOW);
        Vector3 b = Vector3Add(e.pos, {0, 0.1f, 0});
        DrawLine3D(b, Vector3Add(b, e.vel), SKYBLUE);                        // velocidad
        Vector3 toP = Vector3Normalize(Flat(Vector3Subtract(G.player.pos, e.pos)));
        DrawLine3D(Vector3Add(b, {0, 0.05f, 0}), Vector3Add(b, Vector3Add(Vector3Scale(toP, 1.5f), {0, 0.05f, 0})), ORANGE);  // direccion al jugador
    }
}

// =====================================================================
//  Proyectiles: granadas (jugador) y rocas (jefe)
// =====================================================================
void ThrowGrenade(Vector3 from, Vector3 vel) {
    Projectile p = {};
    p.pos = from;
    p.vel = vel;
    p.spinAxis = Vector3Normalize({Frand(-1, 1), 0.3f, Frand(-1, 1)});
    p.omega = 10.0f;
    p.fuse = 2.0f;
    p.grenade = true;
    p.alive = true;
    p.life = 10;
    G.projectiles.push_back(p);
}

// Integracion semi-implicita de Euler + rebotes con restitucion e
bool StepGrenade(Vector3& pos, Vector3& vel, float dt) {
    const float e = 0.45f, rad = 0.12f;
    bool bounced = false;
    vel.y -= GRAVITY * dt;                    // v = v0 + a·Δt
    pos = Vector3Add(pos, Vector3Scale(vel, dt));   // x = x0 + v·Δt
    if (pos.y < rad) {                        // suelo
        pos.y = rad;
        if (vel.y < 0) {
            if (vel.y < -1.0f) bounced = true;
            vel.y = -vel.y * e;
            vel.x *= 0.7f;
            vel.z *= 0.7f;
        }
    }
    for (const BoundingBox& b : G.level.colliders) {   // paredes: reflexion v' = v - (1+e)(v·n)n
        if (pos.x < b.min.x - rad || pos.x > b.max.x + rad || pos.y < b.min.y - rad || pos.y > b.max.y + rad ||
            pos.z < b.min.z - rad || pos.z > b.max.z + rad) continue;
        float pen[6] = {pos.x - (b.min.x - rad), (b.max.x + rad) - pos.x, pos.y - (b.min.y - rad),
                        (b.max.y + rad) - pos.y, pos.z - (b.min.z - rad), (b.max.z + rad) - pos.z};
        int k = 0;
        for (int i = 1; i < 6; i++) if (pen[i] < pen[k]) k = i;
        Vector3 nrm[6] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
        Vector3 nn = nrm[k];
        pos = Vector3Add(pos, Vector3Scale(nn, pen[k]));
        float vn = Vector3DotProduct(vel, nn);
        if (vn < 0) {
            vel = Vector3Subtract(vel, Vector3Scale(nn, (1 + e) * vn));
            if (vn < -1.0f) bounced = true;
        }
    }
    if (G.level.hasCeiling && pos.y > G.level.ceilingY - rad && vel.y > 0) vel.y = -vel.y * e;
    return bounced;
}

void Explode(Vector3 at, float radius, float damage, bool fromPlayer) {
    SpawnParticles(PK_FIRE, at, 40, {0, 3, 0}, 7);
    SpawnParticles(PK_SMOKE, at, 26, {0, 2, 0}, 3);
    SpawnParticles(PK_SPARK, at, 30, {0, 6, 0}, 10);
    SpawnParticles(PK_DIRT, at, 20, {0, 6, 0}, 5);
    AddTempLight(Vector3Add(at, {0, 1, 0}), Color{255, 160, 60, 255}, 5.0f, 16, 0.35f);
    PlaySfxAt(A.sExplosion, 2, at, 1.0f, 1.0f, 0.1f, 70.0f);
    float dp = Vector3Distance(at, G.player.pos);
    ApplyCameraShake(Clamp(1.2f - dp / 20.0f, 0.0f, 1.0f));
    if (damage <= 0) return;
    for (auto& e : G.enemies) {
        if (e.state == EN_DEAD || e.state == EN_DYING) continue;
        Vector3 c = Vector3Add(e.pos, {0, 1, 0});
        float d = Vector3Distance(at, c);
        if (d > radius) continue;
        float f = 1.0f - d / radius;   // decae linealmente con la distancia
        Vector3 dir = Vector3Normalize(Vector3Subtract(c, at));
        DamageEnemy(e, damage * f, Vector3Scale(dir, 700.0f * f), false);
    }
    if (fromPlayer && dp < radius * 0.6f) DamagePlayer(30.0f * (1.0f - dp / (radius * 0.6f)), at);
}

void UpdateProjectiles(float dt) {
    Player& pl = G.player;
    for (auto& p : G.projectiles) {
        if (!p.alive) continue;
        p.life -= dt;
        p.spin += p.omega * dt;   // rotacion propia: θ = θ0 + ω·t
        if (p.grenade) {
            if (StepGrenade(p.pos, p.vel, dt)) PlaySfxAt(A.sBounce, 3, p.pos, 0.5f, 1.0f, 0.08f, 30.0f);
            p.omega *= expf(-0.8f * dt);
            p.fuse -= dt;
            if (p.fuse <= 0) {
                Explode(p.pos, 6.5f, 260.0f, true);
                p.alive = false;
            }
        } else {
            // roca del jefe: solo gravedad (sin arrastre)
            p.vel.y -= GRAVITY * dt;
            p.pos = Vector3Add(p.pos, Vector3Scale(p.vel, dt));
            SpawnParticles(PK_DUST, p.pos, 1, {0, 0, 0}, 0.3f);
            Vector3 pc = Vector3Add(pl.pos, {0, 1.0f, 0});
            bool hitPlayer = Vector3Distance(p.pos, pc) < 1.0f;
            bool hitWorld = p.pos.y <= 0.3f;
            for (const BoundingBox& b : G.level.colliders)
                if (CheckCollisionBoxSphere(b, p.pos, 0.3f)) { hitWorld = true; break; }
            if (hitPlayer || hitWorld || p.life <= 0) {
                SpawnParticles(PK_ROCK, p.pos, 16, {0, 4, 0}, 5);
                SpawnParticles(PK_DUST, p.pos, 10, {0, 2, 0}, 3);
                PlaySfxAt(A.sRockImpact, 2, p.pos, 1.0f, 1.0f, 0.08f, 50.0f);
                float d = Vector3Distance(p.pos, pc);
                if (hitPlayer) DamagePlayer(32.0f, p.pos);
                else if (d < 3.0f) DamagePlayer(22.0f * (1.0f - d / 3.0f), p.pos);
                ApplyCameraShake(Clamp(0.8f - d / 15.0f, 0, 0.8f));
                p.alive = false;
            }
        }
    }
    G.projectiles.erase(std::remove_if(G.projectiles.begin(), G.projectiles.end(), [](const Projectile& p) { return !p.alive; }), G.projectiles.end());
}

void DrawProjectiles() {
    for (const Projectile& p : G.projectiles) {
        if (!p.alive) continue;
        Model* m = GetModel(p.grenade ? "blaster/grenade-a" : "survival/rock-c");
        float s = p.grenade ? 1.3f : 2.2f;
        Matrix M = MatrixMultiply(MatrixMultiply(MatrixScale(s, s, s), MatrixRotate(p.spinAxis, p.spin)), MatrixTranslate(p.pos.x, p.pos.y - (p.grenade ? 0.12f : 0.3f), p.pos.z));
        for (int i = 0; i < m->meshCount; i++) {
            Material& mat = m->materials[m->meshMaterial[i]];
            Color old = mat.maps[MATERIAL_MAP_DIFFUSE].color;
            if (!p.grenade) mat.maps[MATERIAL_MAP_DIFFUSE].color = Color{170, 140, 120, 255};
            DrawMesh(m->meshes[i], mat, MatrixMultiply(m->transform, M));
            mat.maps[MATERIAL_MAP_DIFFUSE].color = old;
        }
        if (p.grenade && fmodf(p.fuse, 0.3f) < 0.1f) DrawSphere(Vector3Add(p.pos, {0, 0.15f, 0}), 0.05f, RED);
    }
}
