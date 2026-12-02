// =====================================================================
//  PAMPA MUERTA (nombre provisional) - Shooter de supervivencia por oleadas
//  Proyecto Semestral - Fundamentos Teoricos de Video Juegos
//  Biblioteca: raylib 5.5 (C++17)
//
//  Este header declara TODAS las estructuras y modulos del juego:
//    assets.cpp  -> carga de modelos, shader de iluminacion, fuentes, sonidos
//    level.cpp   -> definicion de los 4 niveles, colisiones, campo de flujo (BFS)
//    player.cpp  -> jugador (camara FPS, movimiento), armas y granadas
//    enemy.cpp   -> enemigos (IA con vectores), jefe y proyectiles balisticos
//    fx.cpp      -> particulas, trazadoras, textos flotantes
//    game.cpp    -> estados del juego, oleadas, tienda, HUD y menus
//    main.cpp    -> ventana y bucle principal
// =====================================================================
#pragma once
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <vector>
#include <string>

// ---- Nombre del juego: cambiar SOLO aqui -----------------------------
#define GAME_TITLE     "ZONA Z: TARAPACÁ"           // titulo de la ventana
#define GAME_NAME_MAIN "ZONA Z"
#define GAME_NAME_SUB  "TARAPACÁ"
#define GAME_SUBTITLE  "Supervivencia en la pampa salitrera"

constexpr int   SCREEN_W  = 1280;
constexpr int   SCREEN_H  = 720;
constexpr float GRAVITY   = 9.81f;   // m/s^2 (1 unidad = 1 metro)
constexpr int   MAX_LIGHTS = 8;
constexpr int   NUM_LEVELS = 4;

// =====================================================================
//  Utilidades matematicas pequenas
// =====================================================================
inline float Frand(float a, float b) { return a + (b - a) * (GetRandomValue(0, 10000) / 10000.0f); }
inline Vector3 V3(float x, float y, float z) { return Vector3{x, y, z}; }
inline Vector3 Flat(Vector3 v) { return Vector3{v.x, 0, v.z}; }
inline float Approach(float cur, float target, float delta) {
    return cur < target ? fminf(cur + delta, target) : fmaxf(cur - delta, target);
}
// Color en formato vector (0..1) para el shader
inline Vector3 ColV(Color c, float k = 1.0f) { return Vector3{c.r / 255.0f * k, c.g / 255.0f * k, c.b / 255.0f * k}; }

// =====================================================================
//  Render / Assets
// =====================================================================
struct LightSrc {          // luz puntual (faroles, fogatas, fogonazos, explosiones)
    Vector3 pos;
    Vector3 color;         // ya multiplicado por intensidad
    float   radius;
    float   flicker;       // 0 = fija, >0 = parpadeo de fuego
    float   life;          // <0 = permanente; >0 = temporal (segundos)
};

// Personaje formado por 6 piezas rigidas (piernas, torso, brazos, cabeza).
// Animamos rotando cada pieza alrededor de su pivote (movimiento rotacional).
enum CharPart { PART_LEG_L, PART_LEG_R, PART_TORSO, PART_ARM_L, PART_ARM_R, PART_HEAD, PART_COUNT };
struct CharModel {
    Model   model;
    int     meshOf[PART_COUNT];     // indice de malla de cada parte (-1 si no existe)
    Vector3 pivot[PART_COUNT];      // pivote en espacio del modelo
    float   height;                 // alto en espacio del modelo
};

struct Assets {
    Shader lit;
    int locViewPos, locSunDir, locSunColor, locAmbient, locFogColor, locFogDensity;
    int locFlashOn, locFlashPos, locFlashDir, locLightCount, locEmissive;
    int locLightPos[MAX_LIGHTS], locLightColor[MAX_LIGHTS], locLightRadius[MAX_LIGHTS];

    Font fontTitle, fontBody;
    Texture2D texBlob, texVignette, texSand, texRock, texWood, texMetal, texDirt, texPlank, texCalamina, texConcrete, texWhite;
    Material  matBlob;
    Mesh      meshQuad;   // plano 1x1 (sombras)
    Mesh      meshUnitCube;

    // Sonidos (generados por codigo: ondas + ruido)
    Sound sPistol[4], sShotgun[3], sRifle[5], sSniper[2];
    Sound sReload, sEmpty, sHit[3], sHeadshot, sKill, sGroan[6], sHurt, sExplosion[2], sBuy, sDeny;
    Sound sWaveStart, sWaveEnd, sStep[4], sThrow, sBounce[3], sBossRoar, sSwitch, sWind, sRockImpact[2];
    // Voces por tipo de mutante: [0]=Caminante [1]=Corredor [2]=Tanque [3]=Anima [4]=El Capataz
    Sound sVoice[5][6];
    int   nVoice[5];
};
extern Assets A;

void    LoadAssets();
void    UnloadAssets();
Model*  GetModel(const std::string& name);          // ej: "graveyard/pine"
CharModel* GetChar(const std::string& name);         // ej: "character-zombie"
void    PlaySfx(Sound* pool, int count, float vol = 1.0f, float pitchVar = 0.08f);
void    PlaySfx1(Sound s, float vol = 1.0f, float pitch = 1.0f);
// Sonido 3D (audio3d.cpp): atenuacion por distancia + paneo segun la camara
void    PlaySfxAt(Sound* pool, int count, Vector3 pos, float vol, float pitch = 1.0f, float pitchVar = 0.08f, float maxDist = 40.0f);
void    InitVoices();
bool    PlayEnemyVoice(int enemyIndex, bool roar, float vol, float pitch);
void    UpdateVoices();
void    StopAllVoices();
Mesh    GenBoxMeshUV(Vector3 size, float uvPerMeter);
void    SetLitEmissive(float e);
void    DrawTextC(Font f, const char* txt, float x, float y, float size, Color c, float spacing = 1.0f);   // centrado
void    DrawTextL(Font f, const char* txt, float x, float y, float size, Color c, float spacing = 1.0f);   // izquierda
void    DrawTextR(Font f, const char* txt, float x, float y, float size, Color c, float spacing = 1.0f);   // derecha

// =====================================================================
//  Nivel
// =====================================================================
struct Prop {
    Model*  model;
    Matrix  transform;
    Color   tint;
    bool    isBox;      // caja procedural (mesh + material propio)
    Mesh*   mesh;
    Material* mat;
};

struct LevelDef {
    const char* name;
    const char* subtitle;
    const char* conceptTitle;
    const char* conceptText;
    const char* historyText;
    int   waves;
    bool  boss;
    Color skyTop, skyBottom, fogColor, ambient, sunColor;
    Vector3 sunDir;
    float fogDensity;
    bool  flashlight;
    bool  night;
};

struct Level {
    int index;
    const LevelDef* def;
    float halfSize;                       // arena cuadrada [-h, h]
    std::vector<Prop> props;
    std::vector<BoundingBox> colliders;   // cajas solidas (AABB)
    std::vector<LightSrc> lights;         // luces fijas del escenario
    std::vector<Vector3> spawns;          // puntos de aparicion de enemigos
    Vector3 playerStart;
    float   playerYaw;
    Vector3 supplyPos;                    // caja de suministros (municion + botiquin)
    float   supplyYaw;
    // Campo de flujo (BFS) para navegacion de enemigos
    int   gridN;
    float cell;
    std::vector<unsigned char> blocked;
    std::vector<int> dist;
    float flowTimer;
    // Mallas/materiales propios del nivel
    std::vector<Mesh*> meshes;
    std::vector<Material*> mats;
    Mesh  groundMesh;
    Material groundMat;
    Mesh  ceilingMesh;
    bool  hasCeiling;
    float ceilingY;
};

extern const LevelDef LEVEL_DEFS[NUM_LEVELS];
void BuildLevel(Level& L, int index);
void FreeLevel(Level& L);
void DrawLevel(const Level& L, Camera3D cam, float time);
// Colision circulo (XZ) vs cajas del nivel; devuelve true si hubo contacto
bool ResolveCircleVsWorld(const Level& L, Vector3& pos, float radius, float height, Vector3* outNormal = nullptr);
// Rayo contra el mundo: distancia al primer impacto (o maxDist)
float RaycastWorld(const Level& L, Ray ray, float maxDist, Vector3* hitNormal = nullptr);
bool  LineOfSight(const Level& L, Vector3 a, Vector3 b);
void  UpdateFlowField(Level& L, Vector3 target);
Vector3 FlowDirection(const Level& L, Vector3 pos);

// =====================================================================
//  Armas y jugador
// =====================================================================
enum WeaponId { W_PISTOL, W_SHOTGUN, W_RIFLE, W_SNIPER, W_COUNT };
struct WeaponDef {
    const char* name;
    const char* model;
    float damage;
    float fireRate;      // disparos por segundo
    float spread;        // radianes (cono de dispersion)
    int   pellets;
    int   magSize;
    int   reserveMax;
    float reloadTime;
    bool  automatic;
    float recoil;        // patada angular (rad)
    float impulse;       // impulso N*s aplicado al enemigo (J = F*dt)
    int   penetration;   // cuantos enemigos atraviesa
    int   price;
    float adsFov;
    Vector3 viewOffset;  // posicion del modelo en pantalla (derecha, abajo, adelante)
    float viewScale;
    Color flash;
};
extern const WeaponDef WEAPONS[W_COUNT];

// Mejoras independientes por arma (cada una con niveles 0..UP_MAX)
enum UpgradeType { UP_DAMAGE, UP_MAG, UP_RELOAD, UP_ACCURACY, UP_COUNT };
constexpr int UP_MAX = 3;
struct WeaponState { bool owned; int mag; int reserve; int up[UP_COUNT]; };
extern const char* UPGRADE_NAMES[UP_COUNT];
extern const char* UPGRADE_DESC[UP_COUNT];
int UpgradeCost(int w, int type, int level);
int UpgradeTotal(const WeaponState& ws);
float EffectiveReload(int w, const WeaponState& ws);
float EffectiveSpread(int w, const WeaponState& ws);
float EffectiveRecoil(int w, const WeaponState& ws);
int AmmoCost(int w);
constexpr int GRENADE_PRICE = 600;
constexpr int MEDKIT_PRICE = 750;     // botiquin: +50 de salud
constexpr int MEDKIT_HEAL = 50;
constexpr int WAVE_HEAL = 25;          // salud recuperada al superar una oleada

struct Player {
    Vector3 pos;           // posicion de los pies
    Vector3 vel;           // velocidad (m/s)
    float yaw, pitch;
    bool  onGround;
    float health, maxHealth;
    float regenDelay;
    float hurtFlash;
    float bobPhase, bobAmount;
    float landKick;
    float stepTimer;
    int   fichas;          // moneda: fichas salitreras
    WeaponState weapons[W_COUNT];
    int   current;
    int   grenades;
    float fireCooldown;
    float reloadTimer;     // >0 recargando
    float switchTimer;
    float recoilAngle, recoilVel;     // resorte amortiguado (rotacional)
    float recoilYaw;
    float aimT;            // 0 = cadera, 1 = apuntando
    float spreadBonus;
    float muzzleTimer;
    float grenadeHold;     // >0 apuntando granada
    float crouchT;         // 0 = de pie, 1 = agachado (transicion suave)
    bool  crouchToggle;    // tecla C: alterna agacharse
    float shake;           // "trauma" de camara
    float swayX, swayY;
    Vector3 lastHurtFrom;
    float hurtDirTimer;
    float hitMarker;
    bool  hitMarkerHead;
    bool  alive;
};

void InitPlayer(Player& p, Vector3 start, float yaw);
void UpdatePlayer(float dt);
Camera3D GetPlayerCamera(const Player& p);
Vector3 PlayerForward(const Player& p);
Vector3 PlayerEye(const Player& p);
void DrawViewModel(const Camera3D& cam, float time);
void DamagePlayer(float dmg, Vector3 from);
float CurrentFov();

// =====================================================================
//  Enemigos y proyectiles
// =====================================================================
enum EnemyType { E_WALKER, E_RUNNER, E_TANK, E_GHOST, E_BOSS, E_TYPE_COUNT };
struct EnemyDef {
    const char* name;
    const char* model;
    float scale, hp, speed, damage, mass, radius;
    int   reward;
    Color tint;
};
extern const EnemyDef ENEMY_DEFS[E_TYPE_COUNT];

enum EnemyState { EN_RISING, EN_CHASE, EN_ATTACK, EN_DYING, EN_DEAD };
struct Enemy {
    EnemyType type;
    EnemyState state;
    Vector3 pos, vel;
    float yaw;
    float hp, maxHp;
    float speedMul;
    float timer;         // temporizador del estado
    float animT;
    float attackCd;
    bool  attackHit;
    float fallAngle, fallOmega;   // caida como barra rigida
    float fallDir;                // +1 adelante / -1 atras
    float hitFlash;
    float groanTimer;
    float stuckTimer;
    Vector3 lastPos;
    // jefe
    float throwCd;
    float summonCd;
    int   phase;
    float zig;           // fase del zigzag (fantasmas)
};

struct Projectile {
    Vector3 pos, vel;
    Vector3 spinAxis;
    float spin, omega;     // rotacion (rad, rad/s)
    float fuse;
    float life;
    bool  grenade;         // true = granada del jugador, false = roca del jefe
    int   bounces;
    bool  alive;
};

void SpawnEnemy(EnemyType t, Vector3 pos, float hpMul, float speedMul);
void UpdateEnemies(float dt);
void DrawEnemies(const Camera3D& cam);
void DrawEnemyShadows();
// Aplica dano a un enemigo con un impulso (vector) -> devuelve true si muere
bool DamageEnemy(Enemy& e, float dmg, Vector3 impulse, bool headshot);
void UpdateProjectiles(float dt);
void DrawProjectiles();
void ThrowGrenade(Vector3 from, Vector3 vel);
void Explode(Vector3 at, float radius, float damage, bool fromPlayer);
// Rayo contra enemigos: cuerpo (caja) y cabeza (esfera)
struct EnemyHit { int index; float dist; bool head; Vector3 point; };
void RaycastEnemies(Ray ray, float maxDist, std::vector<EnemyHit>& out);
BoundingBox EnemyBodyBox(const Enemy& e);
Vector3 EnemyHeadCenter(const Enemy& e, float* radius);
// Resuelve el angulo de lanzamiento para impactar un objetivo (tiro parabolico)
bool SolveBallisticArc(Vector3 from, Vector3 to, float speed, Vector3* outVel);
// Un paso de integracion de la granada (gravedad + rebotes). Lo usan la granada
// real y la prediccion de trayectoria, asi ambas coinciden exactamente.
bool StepGrenade(Vector3& pos, Vector3& vel, float dt);
void DrawGrenadeArc();
void DrawEnemyDebug();
float EffectiveDamage(int w, const WeaponState& ws);
int   EffectiveMag(int w, const WeaponState& ws);
int   EffectiveReserve(int w, const WeaponState& ws);
Vector3 MuzzlePosition();

// =====================================================================
//  Efectos
// =====================================================================
enum ParticleKind { PK_BLOOD, PK_DUST, PK_SPARK, PK_FIRE, PK_SMOKE, PK_SHELL, PK_DIRT, PK_GHOST, PK_ROCK };
struct Particle {
    ParticleKind kind;
    Vector3 pos, vel;
    float life, maxLife, size;
    float rot, rotVel;
    Color color;
    bool gravity;
};
struct Tracer { Vector3 a, b; float life; Color c; };
struct FloatText { Vector3 pos; std::string text; float life; Color c; float size; };

void SpawnParticles(ParticleKind k, Vector3 pos, int n, Vector3 baseVel, float spread);
void SpawnShell(Vector3 pos, Vector3 right, Vector3 up);
void AddTracer(Vector3 a, Vector3 b, Color c);
void AddFloatText(Vector3 pos, const std::string& t, Color c, float size = 26);
void AddTempLight(Vector3 pos, Color c, float intensity, float radius, float life);
void UpdateFx(float dt);
void DrawFx(const Camera3D& cam);
void DrawFloatTexts(const Camera3D& cam);

// =====================================================================
//  Juego (estado global)
// =====================================================================
enum GameState { GS_SPLASH, GS_MENU, GS_LEVEL_SELECT, GS_HELP, GS_SETTINGS, GS_PLAY, GS_PAUSE, GS_CONTROLS, GS_SHOP, GS_LEVEL_DONE, GS_GAMEOVER, GS_VICTORY };

// Configuracion del jugador (se guarda en settings.cfg)
struct Settings {
    float masterVolume = 0.8f;   // volumen general 0..1
    float ambientVolume = 0.6f;  // viento / ambiente 0..1
    float sensitivity = 1.0f;    // multiplicador de sensibilidad del raton
    float fov = 78.0f;           // campo de vision (grados)
    bool  invertY = false;
    bool  showFps = false;
    bool  fullscreen = false;
    bool  swapStereo = false;    // invierte izquierda/derecha del sonido 3D
    bool  vsync = true;          // limitar FPS al refresco del monitor
};
extern Settings S;
void LoadSettings();
void SaveSettings();
void ApplySettings();
enum WavePhase { WP_BREAK, WP_ACTIVE };

struct Message { std::string big, small; float life, maxLife; Color c; };

struct Stats { int kills, headshots, shots, hits, fichasEarned; float time; };

struct Game {
    GameState state;
    Level level;
    int   levelIndex;
    bool  levelLoaded;
    Player player;
    Player savedPlayer;               // inventario al inicio del nivel (para reintentar)
    std::vector<Enemy> enemies;
    std::vector<Projectile> projectiles;
    std::vector<Particle> particles;
    std::vector<Tracer> tracers;
    std::vector<FloatText> texts;
    std::vector<LightSrc> tempLights;
    int   wave;
    WavePhase phase;
    float phaseTimer;
    int   toSpawn;
    int   spawnedThisWave;
    float spawnTimer;
    bool  bossSpawned;
    int   bossIndex;
    float time;
    float realTime;
    bool  showPhysics;
    Stats stats;
    Message msg;
    int   menuSel;
    // datos para el panel de fisica
    float lastImpulse;
    Vector3 lastImpulseVec;
    int   collisionTests;
    float lastFallOmega;
    float menuCamAngle;
    bool  quit;
    int   ignoreMouse;
    bool  autoRun;        // modo de medicion: el jugador corre solo    // cuadros a ignorar el raton (al capturarlo hay un salto)
};
extern Game G;

void GameInit();
void GameUpdate(float dt);
void GameDraw();
void GameShutdown();
void ShowMessage(const std::string& big, const std::string& small, Color c, float dur = 3.0f);
void AddFichas(int n, Vector3 where);
void ApplyCameraShake(float amount);
