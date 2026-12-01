// =====================================================================
//  level.cpp - Los 4 niveles: construccion del escenario, colisiones
//  (circulo vs AABB, rayo vs AABB) y campo de flujo (BFS) para la IA.
// =====================================================================
#include "game.h"
#include <cmath>
#include <queue>

// ---------------------------------------------------------------------
//  Definicion de niveles (textos educativos incluidos)
// ---------------------------------------------------------------------
const LevelDef LEVEL_DEFS[NUM_LEVELS] = {
    {"OFICINA SALITRERA", "Nivel 1  ·  Atardecer en la pampa",
     "LEYES DE NEWTON Y VECTORES",
     "Tu movimiento es un vector: la direccion WASD se normaliza (|d| = 1) y la velocidad se acerca a la deseada con "
     "una aceleracion, v = v0 + a·Δt. Los mutantes te persiguen siguiendo el vector unitario (P_jugador - P_enemigo) / "
     "|P_jugador - P_enemigo|. Cada bala aplica un impulso J = F·Δt y el enemigo retrocede Δv = J / m: los mas pesados "
     "casi no se mueven.",
     "Entre 1880 y 1930 cientos de oficinas salitreras funcionaron en la pampa de Tarapaca. A los obreros se les pagaba "
     "con fichas que solo servian en la pulperia de la propia oficina.",
     5, false, Color{38, 52, 96, 255}, Color{236, 146, 84, 255}, Color{214, 150, 104, 255}, Color{112, 92, 92, 255},
     Color{255, 196, 140, 255}, {-0.55f, -0.45f, 0.7f}, 0.014f, false, false},
    {"LA MINA", "Nivel 2  ·  Galerias subterraneas",
     "COLISIONES Y RAYOS",
     "Cada disparo es un rayo R(t) = O + t·D. Se calcula su interseccion con cajas (AABB) y esferas (cabezas) y gana el "
     "impacto de menor t. La linterna ilumina un cono: un punto se ve si cos θ = D·(P - O) / |P - O| supera un umbral. "
     "Jugador y enemigos chocan como circulos contra cajas: se busca el punto mas cercano de la caja y se empuja a lo "
     "largo de la normal.",
     "El caliche, mineral del que se extraia el salitre, se sacaba con explosivos y a pala. Era un trabajo peligroso y "
     "agotador.",
     6, false, Color{6, 6, 8, 255}, Color{14, 12, 12, 255}, Color{10, 8, 8, 255}, Color{34, 30, 34, 255},
     Color{0, 0, 0, 255}, {0, -1, 0}, 0.045f, true, true},
    {"CEMENTERIO DE LA PAMPA", "Nivel 3  ·  Noche de niebla",
     "TIRO PARABOLICO",
     "Las granadas (tecla G) siguen y(t) = y0 + v0y·t - ½·g·t², con g = 9,81 m/s². Manten G para ver la trayectoria "
     "predicha. Al tocar el suelo rebotan: la componente normal de la velocidad se invierte y se multiplica por el "
     "coeficiente de restitucion e = 0,45. En las paredes el vector se refleja: v' = v - 2(v·n)n.",
     "Los cementerios de las oficinas salitreras, con sus cruces de madera en medio del desierto, son hoy parte de la "
     "memoria de la pampa.",
     7, false, Color{8, 12, 28, 255}, Color{40, 52, 78, 255}, Color{36, 44, 62, 255}, Color{58, 66, 96, 255},
     Color{110, 130, 190, 255}, {0.4f, -0.6f, -0.5f}, 0.032f, false, true},
    {"PLANTA DE LIXIVIACION", "Nivel 4  ·  El origen del gas",
     "MOVIMIENTO ROTACIONAL",
     "Cuando un mutante cae lo modelamos como una barra rigida que pivota en sus pies: α = (3g / 2L)·sin θ, y la "
     "velocidad angular crece ω += α·Δt. El Capataz lanza rocas resolviendo el tiro parabolico: tan θ = (v² ± "
     "√(v⁴ - g(g·x² + 2y·v²))) / (g·x). Las balizas de alarma giran con velocidad angular constante ω.",
     "La planta disolvia el caliche en grandes estanques con agua caliente (lixiviacion). En el juego, una fuga quimica "
     "de esta planta libero el gas que creo a los mutantes.",
     4, true, Color{20, 6, 8, 255}, Color{70, 24, 22, 255}, Color{52, 22, 22, 255}, Color{100, 78, 84, 255},
     Color{140, 90, 90, 255}, {0.3f, -0.7f, 0.4f}, 0.026f, false, true},
};

// ---------------------------------------------------------------------
//  Utilidades de construccion
// ---------------------------------------------------------------------
static Level* gL = nullptr;

// Caja envolvente alineada a ejes de un modelo transformado:
// se transforman las 8 esquinas y se toma min/max.
static BoundingBox TransformBox(BoundingBox b, Matrix m) {
    Vector3 c[8] = {{b.min.x, b.min.y, b.min.z}, {b.max.x, b.min.y, b.min.z}, {b.min.x, b.max.y, b.min.z},
                    {b.max.x, b.max.y, b.min.z}, {b.min.x, b.min.y, b.max.z}, {b.max.x, b.min.y, b.max.z},
                    {b.min.x, b.max.y, b.max.z}, {b.max.x, b.max.y, b.max.z}};
    BoundingBox r = {{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
    for (auto& p : c) {
        Vector3 q = Vector3Transform(p, m);
        r.min = Vector3Min(r.min, q);
        r.max = Vector3Max(r.max, q);
    }
    return r;
}

static Matrix MakeTransform(Vector3 pos, float rotDeg, float scale) {
    return MatrixMultiply(MatrixMultiply(MatrixScale(scale, scale, scale), MatrixRotateY(rotDeg * DEG2RAD)),
                          MatrixTranslate(pos.x, pos.y, pos.z));
}

// Agrega un modelo .glb al escenario. shrink reduce la caja de colision.
static void AddModel(const char* name, Vector3 pos, float rotDeg, float scale, bool collide = true,
                     Color tint = WHITE, float shrink = 0.0f) {
    Prop p = {};
    p.model = GetModel(name);
    p.transform = MakeTransform(pos, rotDeg, scale);
    p.tint = tint;
    gL->props.push_back(p);
    if (collide) {
        BoundingBox b = TransformBox(GetModelBoundingBox(*p.model), p.transform);
        b.min.x += shrink; b.min.z += shrink; b.max.x -= shrink; b.max.z -= shrink;
        gL->colliders.push_back(b);
    }
}

// Caja procedural texturizada
static void AddBox(Vector3 center, Vector3 size, Texture2D tex, float uvk, Color tint = WHITE, bool collide = true,
                   float emissive = 0.0f) {
    Mesh* m = new Mesh(GenBoxMeshUV(size, uvk));
    Material* mat = new Material(LoadMaterialDefault());
    mat->shader = A.lit;
    mat->maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    mat->maps[MATERIAL_MAP_DIFFUSE].color = tint;
    mat->maps[MATERIAL_MAP_EMISSION].value = emissive;   // usamos 'value' para guardar emision
    gL->meshes.push_back(m);
    gL->mats.push_back(mat);
    Prop p = {};
    p.isBox = true;
    p.mesh = m;
    p.mat = mat;
    p.tint = tint;
    p.transform = MatrixTranslate(center.x, center.y, center.z);
    gL->props.push_back(p);
    if (collide)
        gL->colliders.push_back({Vector3Subtract(center, Vector3Scale(size, 0.5f)), Vector3Add(center, Vector3Scale(size, 0.5f))});
}

static void AddLight(Vector3 pos, Color c, float intensity, float radius, float flicker = 0.0f) {
    gL->lights.push_back({pos, ColV(c, intensity), radius, flicker, -1.0f});
}


// Casa de la oficina: bloques de ladrillo con fachada hacia afuera y techo de calamina
static void AddHouse(float cx, float cz, int w, int d, float s, bool painted) {
    float x0 = cx - (w - 1) * s * 0.5f, z0 = cz - (d - 1) * s * 0.5f;
    for (int i = 0; i < w; i++)
        for (int j = 0; j < d; j++) {
            bool edgeZ0 = j == 0, edgeZ1 = j == d - 1, edgeX0 = i == 0, edgeX1 = i == w - 1;
            if (!(edgeZ0 || edgeZ1 || edgeX0 || edgeX1)) continue;
            float rot = edgeZ1 ? 0.0f : edgeZ0 ? 180.0f : edgeX1 ? 90.0f : 270.0f;
            const char* piece = painted ? "urban/wall-a-painted" : "urban/wall-a";
            int r = (i * 7 + j * 13 + (int)cx) % 5;
            if (r == 1) piece = "urban/wall-a-window";
            if (r == 3 && (edgeZ0 || edgeZ1)) piece = "urban/wall-a-door";
            AddModel(piece, {x0 + i * s, 0, z0 + j * s}, rot, s, false);
        }
    float W = w * s, D = d * s;
    gL->colliders.push_back({{cx - W / 2, 0, cz - D / 2}, {cx + W / 2, s, cz + D / 2}});
    // techo de calamina (chapa corrugada) levemente inclinado hacia afuera visualmente con un alero
    AddBox({cx, s + 0.15f, cz}, {W + 0.8f, 0.3f, D + 0.8f}, A.texCalamina, 0.5f, WHITE, false);
}

static void Perimeter(float h, float wallH, Texture2D tex, Color tint, float thick = 2.0f) {
    AddBox({0, wallH / 2, -h - thick / 2}, {2 * h + 2 * thick, wallH, thick}, tex, 0.25f, tint);
    AddBox({0, wallH / 2, h + thick / 2}, {2 * h + 2 * thick, wallH, thick}, tex, 0.25f, tint);
    AddBox({-h - thick / 2, wallH / 2, 0}, {thick, wallH, 2 * h}, tex, 0.25f, tint);
    AddBox({h + thick / 2, wallH / 2, 0}, {thick, wallH, 2 * h}, tex, 0.25f, tint);
}

static void SetupGround(Texture2D tex, float uvPerMeter, Color tint) {
    float size = gL->halfSize * 2 + 80;
    gL->groundMesh = GenMeshPlane(size, size, 4, 4);
    for (int i = 0; i < gL->groundMesh.vertexCount; i++) {
        gL->groundMesh.texcoords[i * 2 + 0] *= size * uvPerMeter;
        gL->groundMesh.texcoords[i * 2 + 1] *= size * uvPerMeter;
    }
    UpdateMeshBuffer(gL->groundMesh, 1, gL->groundMesh.texcoords, gL->groundMesh.vertexCount * 2 * sizeof(float), 0);
    gL->groundMat = LoadMaterialDefault();
    gL->groundMat.shader = A.lit;
    gL->groundMat.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    gL->groundMat.maps[MATERIAL_MAP_DIFFUSE].color = tint;
}

static void RingSpawns(float r, int n) {
    for (int i = 0; i < n; i++) {
        float a = i * 2 * PI / n + 0.3f;
        gL->spawns.push_back({cosf(a) * r, 0, sinf(a) * r});
    }
}

// =====================================================================
//  NIVEL 1: Oficina salitrera (atardecer)
// =====================================================================
static void BuildLevel1() {
    float h = 30;
    gL->halfSize = h;
    SetupGround(A.texSand, 0.18f, WHITE);
    // muro perimetral de piedra (pirca) visual + colision
    for (float x = -h + 2; x <= h - 2; x += 4) {
        AddModel(x > 6 && x < 12 ? "graveyard/stone-wall-damaged" : "graveyard/stone-wall", {x, 0, -h + 0.4f}, 0, 4, false);
        AddModel("graveyard/stone-wall", {x, 0, h - 0.4f}, 180, 4, false);
        AddModel("graveyard/stone-wall", {-h + 0.4f, 0, x}, 90, 4, false);
        AddModel(x < -14 && x > -20 ? "graveyard/stone-wall-damaged" : "graveyard/stone-wall", {h - 0.4f, 0, x}, 270, 4, false);
    }
    gL->colliders.push_back({{-h - 2, 0, -h - 2}, {h + 2, 4, -h + 0.8f}});
    gL->colliders.push_back({{-h - 2, 0, h - 0.8f}, {h + 2, 4, h + 2}});
    gL->colliders.push_back({{-h - 2, 0, -h}, {-h + 0.8f, 4, h}});
    gL->colliders.push_back({{h - 0.8f, 0, -h}, {h + 2, 4, h}});

    // casas del campamento (ladrillo + calamina)
    AddHouse(-19, -19, 4, 3, 3.2f, false);
    AddHouse(-19, -4, 4, 3, 3.2f, true);
    AddHouse(-19, 12, 4, 3, 3.2f, false);
    AddHouse(19, -19, 4, 3, 3.2f, true);
    AddHouse(19, -4, 4, 3, 3.2f, false);
    AddHouse(19, 14, 4, 3, 3.2f, true);
    AddHouse(-3, 21, 5, 2, 3.2f, false);

    // chimenea de la oficina (hito visual)
    AddBox({11, 14, 23}, {2.4f, 28, 2.4f}, A.texConcrete, 0.5f, Color{190, 150, 130, 255});
    AddBox({11, 28.3f, 23}, {3.0f, 0.8f, 3.0f}, A.texConcrete, 0.5f, Color{120, 90, 80, 255}, false);
    // galpon de maquinas (calamina)
    AddBox({0, 2.5f, -21}, {12, 5, 6}, A.texCalamina, 0.35f, Color{210, 200, 190, 255});
    AddBox({0, 5.2f, -21}, {13, 0.4f, 7}, A.texCalamina, 0.35f, Color{160, 120, 100, 255}, false);

    // camiones y carga
    AddModel("urban/truck-grey", {7, 0, -12}, 25, 3.5f, true, Color{210, 170, 140, 255}, 0.4f);
    AddModel("urban/truck-green-cargo", {-9, 0, 6}, 90, 3.5f, true, Color{200, 190, 160, 255}, 0.3f);
    AddModel("urban/truck-flat", {9, 0, 10}, -70, 3.5f, true, Color{220, 180, 150, 255}, 0.4f);
    // barriles, pallets, cajas
    Vector3 barrels[] = {{-6, 0, -9}, {-5.2f, 0, -9.6f}, {-5.6f, 0, -8.4f}, {12, 0, 2}, {12.8f, 0, 2.6f}, {-12, 0, 18}, {4, 0, 16}, {4.8f, 0, 15.5f}};
    for (auto b : barrels) AddModel("survival/barrel", b, Frand(0, 360), 3.0f, true, Color{220, 200, 180, 255});
    AddModel("urban/pallet", {-3, 0, -6}, 15, 2.5f, false);
    AddModel("blaster/crate-wide", {-2.5f, 0.15f, -6}, 15, 3.0f, true);
    AddModel("blaster/crate-medium", {14, 0, -10}, 40, 3.0f, true);
    AddModel("blaster/crate-small", {14.8f, 0, -9}, 10, 3.0f, true);
    AddModel("urban/scaffolding-structure", {-13.5f, 0, -12}, 0, 3.2f, false);
    AddModel("urban/detail-barrier-strong-type-a", {3, 0, 4}, 30, 3.0f, true);
    AddModel("urban/detail-barrier-strong-damaged", {-4, 0, 10}, -20, 3.0f, true);
    // rocas y vegetacion seca
    for (int i = 0; i < 14; i++) {
        float a = i * 1.7f, r = 8 + (i * 37 % 17);
        Vector3 p = {cosf(a) * r, 0, sinf(a) * r};
        if (fabsf(p.x) > 14 && fabsf(p.z) < 20) continue;
        AddModel(i % 2 ? "survival/rock-sand-a" : "survival/rock-sand-b", p, i * 40.0f, 3.5f, false);
    }
    // faroles
    Vector3 posts[] = {{-11, 0, -14}, {11, 0, -2}, {-11, 0, 4}, {11, 0, 20}, {0, 0, 12}};
    for (auto p : posts) {
        AddModel("graveyard/lightpost-single", p, 0, 3.5f, true, WHITE, 0.3f);
        AddLight({p.x, 3.6f, p.z}, Color{255, 170, 90, 255}, 1.2f, 11, 0.2f);
    }
    AddLight({0, 2.5f, -17.5f}, Color{255, 140, 60, 255}, 1.0f, 9, 0.3f);

    // estaciones

    RingSpawns(26.5f, 12);
    gL->supplyPos = {0, 0, -16.5f};
    gL->supplyYaw = 0;
    gL->playerStart = {0, 0, 0};
    gL->playerYaw = 0;
}

// =====================================================================
//  NIVEL 2: La mina (oscuridad + linterna)
// =====================================================================
static void BuildLevel2() {
    float h = 22;
    gL->halfSize = h;
    SetupGround(A.texDirt, 0.25f, WHITE);
    gL->hasCeiling = true;
    gL->ceilingY = 7.0f;
    gL->ceilingMesh = GenBoxMeshUV({2 * h + 6, 1.0f, 2 * h + 6}, 0.15f);
    Perimeter(h, 9, A.texRock, Color{150, 130, 115, 255}, 3);

    // pilares de roca
    Vector3 pillars[] = {{-10, 0, -10}, {10, 0, -9}, {-9, 0, 9}, {11, 0, 11}, {0, 0, 15}, {0, 0, -15}, {-16, 0, 0}, {16, 0, 1}};
    for (int i = 0; i < 8; i++) {
        Vector3 p = pillars[i];
        float w = 3.0f + (i % 3);
        AddBox({p.x, 3.5f, p.z}, {w, 7, w * 0.8f}, A.texRock, 0.3f, Color{140, 120, 105, 255});
        AddModel(i % 2 ? "survival/rock-a" : "survival/rock-c", {p.x + w * 0.5f, 0, p.z + 0.6f}, i * 50.0f, 6.0f, false, Color{150, 130, 120, 255});
    }
    // marcos de madera (fortificacion de la galeria)
    for (int i = -2; i <= 2; i++) {
        float z = i * 7.0f;
        AddBox({-5, 3.25f, z}, {0.45f, 6.5f, 0.45f}, A.texWood, 1.0f);
        AddBox({5, 3.25f, z}, {0.45f, 6.5f, 0.45f}, A.texWood, 1.0f);
        AddBox({0, 6.6f, z}, {10.8f, 0.5f, 0.5f}, A.texWood, 1.0f, WHITE, false);
        AddModel("graveyard/lantern-glass", {-4.6f, 4.2f, z}, 90, 2.5f, false);
        AddLight({-4.3f, 4.4f, z}, Color{255, 150, 60, 255}, 1.6f, 9, 0.45f);
    }
    // rieles (vigas bajas visuales)
    AddBox({-1.0f, 0.05f, 0}, {0.15f, 0.1f, 40}, A.texMetal, 1.0f, Color{120, 110, 100, 255}, false);
    AddBox({1.0f, 0.05f, 0}, {0.15f, 0.1f, 40}, A.texMetal, 1.0f, Color{120, 110, 100, 255}, false);
    for (int i = -19; i <= 19; i += 2) AddBox({0, 0.03f, (float)i}, {2.8f, 0.06f, 0.4f}, A.texWood, 1.0f, Color{120, 100, 90, 255}, false);
    // carro minero (caja de metal)
    AddBox({0, 0.9f, -5}, {2.0f, 1.4f, 2.8f}, A.texMetal, 0.8f, Color{170, 120, 90, 255});
    // cajas de explosivos y barriles
    AddModel("blaster/crate-wide", {-14, 0, -16}, 10, 3.0f, true, Color{230, 200, 170, 255});
    AddModel("blaster/crate-medium", {-12.5f, 0, -17}, 40, 3.0f, true);
    AddModel("blaster/crate-medium", {15, 0, -16}, 0, 3.0f, true);
    AddModel("blaster/crate-small", {14, 0, 17}, 20, 3.0f, true);
    AddModel("survival/barrel", {-15, 0, 15}, 0, 3.0f, true);
    AddModel("survival/barrel", {-14.2f, 0, 15.7f}, 0, 3.0f, true);
    AddModel("survival/box-large", {6, 0, 18}, 15, 3.0f, true);
    AddModel("survival/resource-planks", {-7, 0, 18}, 70, 3.0f, false);
    AddModel("survival/tool-pickaxe", {-6, 0.1f, 17}, 30, 3.0f, false);
    AddModel("survival/tool-shovel", {-7.5f, 0.1f, 16.6f}, 80, 3.0f, false);
    for (int i = 0; i < 18; i++) {
        float a = i * 2.3f, r = 6 + (i * 53 % 13);
        AddModel(i % 3 == 0 ? "survival/rock-b" : "survival/resource-stone", {cosf(a) * r, 0, sinf(a) * r}, i * 33.0f, 2.5f, false, Color{140, 120, 110, 255});
    }
    // faroles en los muros
    Vector3 wl[] = {{-20, 4, -12}, {20, 4, -12}, {-20, 4, 12}, {20, 4, 12}};
    for (auto p : wl) AddLight(p, Color{255, 140, 60, 255}, 1.3f, 10, 0.5f);


    gL->spawns = {{-19, 0, -19}, {19, 0, -19}, {-19, 0, 19}, {19, 0, 19}, {0, 0, -19}, {0, 0, 19}, {-19, 0, 6}, {19, 0, -2}, {-19, 0, -8}, {19, 0, 15}};
    gL->supplyPos = {6, 0, 19.5f};
    gL->supplyYaw = 180;
    gL->playerStart = {0, 0, 2};
    gL->playerYaw = 0;
}

// =====================================================================
//  NIVEL 3: Cementerio de la pampa (noche y niebla)
// =====================================================================
static void BuildLevel3() {
    float h = 28;
    gL->halfSize = h;
    SetupGround(A.texDirt, 0.2f, Color{150, 135, 125, 255});
    // reja de fierro perimetral
    for (float x = -h + 1.75f; x <= h - 1.75f; x += 3.5f) {
        AddModel("graveyard/iron-fence", {x, 0, -h + 0.3f}, 0, 3.5f, false);
        AddModel("graveyard/iron-fence", {x, 0, h - 0.3f}, 180, 3.5f, false);
        AddModel("graveyard/iron-fence", {-h + 0.3f, 0, x}, 90, 3.5f, false);
        AddModel("graveyard/iron-fence", {h - 0.3f, 0, x}, 270, 3.5f, false);
    }
    gL->colliders.push_back({{-h - 2, 0, -h - 2}, {h + 2, 4, -h + 0.6f}});
    gL->colliders.push_back({{-h - 2, 0, h - 0.6f}, {h + 2, 4, h + 2}});
    gL->colliders.push_back({{-h - 2, 0, -h}, {-h + 0.6f, 4, h}});
    gL->colliders.push_back({{h - 0.6f, 0, -h}, {h + 2, 4, h}});
    // mausoleos
    AddModel("graveyard/crypt-large", {0, 0, 18}, 180, 3.5f, true, WHITE, 0.2f);
    AddModel("graveyard/crypt-large-roof", {0, 0, 18}, 180, 3.5f, false);
    AddModel("graveyard/crypt", {-16, 0, -16}, 45, 3.5f, true, WHITE, 0.4f);
    AddModel("graveyard/crypt-a", {17, 0, -15}, -30, 3.5f, true, WHITE, 0.3f);
    AddModel("graveyard/crypt-b", {-18, 0, 15}, 120, 3.5f, true, WHITE, 0.3f);
    AddModel("graveyard/crypt-small", {16, 0, 16}, 200, 3.5f, true, WHITE, 0.3f);
    // filas de tumbas y cruces de madera
    const char* stones[] = {"graveyard/gravestone-cross", "graveyard/gravestone-round", "graveyard/gravestone-wide",
                            "graveyard/gravestone-bevel", "graveyard/gravestone-broken", "graveyard/cross-wood",
                            "graveyard/cross-wood", "graveyard/gravestone-decorative"};
    int k = 0;
    for (int row = -3; row <= 3; row++) {
        for (int col = -4; col <= 4; col++) {
            if (row == 0 || col == 0) continue;  // pasillos centrales
            float x = col * 5.0f + (row % 2) * 0.8f, z = row * 5.5f;
            if (fabsf(x) < 4 && fabsf(z) < 4) continue;
            k++;
            const char* s = stones[(((k * 7 + row * 3 + col) % 8) + 8) % 8];   // % puede ser negativo en C++
            bool cross = s[10] == 'c' && s[11] == 'r';
            AddModel(s, {x, 0, z}, Frand(-12, 12) + 180, 2.6f, !cross, WHITE, 0.05f);
            if (k % 3 == 0) AddModel("graveyard/grave-border", {x, 0, z + 1.2f}, 180, 2.6f, false);
        }
    }
    // arboles secos
    Vector3 trees[] = {{-23, 0, -4}, {23, 0, 6}, {-8, 0, -24}, {9, 0, 24}, {-24, 0, 22}, {24, 0, -24}};
    for (auto t : trees) AddModel("graveyard/pine-crooked", t, Frand(0, 360), 4.0f, true, Color{150, 130, 120, 255}, 1.0f);
    // postes de luz y braseros
    Vector3 posts[] = {{-4, 0, -12}, {4, 0, 12}, {-12, 0, 4}, {12, 0, -4}};
    for (auto p : posts) {
        AddModel("graveyard/lightpost-single", p, 0, 3.5f, true, WHITE, 0.3f);
        AddLight({p.x, 3.6f, p.z}, Color{150, 190, 255, 255}, 1.1f, 12, 0.05f);
    }
    Vector3 fires[] = {{-3, 0, 3}, {3, 0, -3}, {-20, 0, -20}, {20, 0, 20}};
    for (auto f : fires) {
        AddModel("graveyard/fire-basket", f, 0, 3.0f, true, WHITE, 0.1f);
        AddLight({f.x, 2.0f, f.z}, Color{255, 120, 40, 255}, 1.8f, 10, 1.0f);
    }
    // velas y detalles
    AddModel("graveyard/candle-multiple", {-1, 0, 15.5f}, 0, 3.0f, false);
    AddModel("graveyard/candle-multiple", {1.2f, 0, 15.5f}, 40, 3.0f, false);
    AddLight({0, 1.0f, 15.0f}, Color{255, 170, 80, 255}, 1.2f, 6, 0.6f);
    AddModel("graveyard/shovel-dirt", {8, 0, -9}, 30, 3.0f, false);
    AddModel("graveyard/coffin-old", {-8, 0, 9}, 75, 3.0f, true, WHITE, 0.1f);


    RingSpawns(24.0f, 14);
    gL->supplyPos = {7, 0, 22};
    gL->supplyYaw = 180;
    gL->playerStart = {0, 0, -6};
    gL->playerYaw = 0;
}

// =====================================================================
//  NIVEL 4: Planta de lixiviacion (jefe final)
// =====================================================================
static void BuildLevel4() {
    float h = 26;
    gL->halfSize = h;
    SetupGround(A.texConcrete, 0.2f, Color{150, 140, 140, 255});
    Perimeter(h, 7, A.texMetal, Color{170, 160, 160, 255}, 2);
    // estanques de lixiviacion con liquido toxico (emisivo)
    Vector3 tanks[] = {{-15, 0, -15}, {15, 0, -15}, {-15, 0, 15}, {15, 0, 15}};
    for (auto t : tanks) {
        AddBox({t.x, 1.5f, t.z}, {8, 3, 6}, A.texMetal, 0.4f, Color{180, 170, 165, 255});
        AddBox({t.x, 2.95f, t.z}, {7.2f, 0.15f, 5.2f}, A.texWhite, 1.0f, Color{90, 255, 120, 255}, false, 0.9f);
        AddLight({t.x, 4.0f, t.z}, Color{80, 255, 110, 255}, 1.4f, 10, 0.15f);
    }
    // estructuras y andamios
    AddModel("urban/scaffolding-structure", {-4, 0, -21}, 0, 3.2f, false);
    AddModel("urban/scaffolding-structure", {4, 0, -21}, 0, 3.2f, false);
    AddModel("urban/scaffolding-structure", {-4, 0, 21}, 180, 3.2f, false);
    AddModel("urban/scaffolding-structure", {4, 0, 21}, 180, 3.2f, false);
    AddModel("urban/truck-grey-cargo", {-21, 0, 0}, 0, 3.5f, true, Color{220, 210, 200, 255}, 0.3f);
    AddModel("urban/truck-green", {21, 0, -2}, 180, 3.5f, true, WHITE, 0.3f);
    // barriles toxicos
    Vector3 barrels[] = {{-7, 0, -8}, {-6.2f, 0, -8.5f}, {7, 0, 8}, {7.8f, 0, 8.6f}, {8, 0, -7}, {-8, 0, 7}, {-7.4f, 0, 7.8f}};
    for (auto b : barrels) AddModel("survival/barrel", b, Frand(0, 360), 3.0f, true, Color{150, 230, 150, 255});
    // tuberias (cajas largas)
    AddBox({0, 5.5f, -15}, {22, 0.6f, 0.6f}, A.texMetal, 1.0f, Color{140, 130, 120, 255}, false);
    AddBox({0, 5.5f, 15}, {22, 0.6f, 0.6f}, A.texMetal, 1.0f, Color{140, 130, 120, 255}, false);
    AddBox({-11.5f, 2.75f, -15}, {0.5f, 5.5f, 0.5f}, A.texMetal, 1.0f, Color{120, 110, 100, 255});
    AddBox({11.5f, 2.75f, -15}, {0.5f, 5.5f, 0.5f}, A.texMetal, 1.0f, Color{120, 110, 100, 255});
    AddBox({-11.5f, 2.75f, 15}, {0.5f, 5.5f, 0.5f}, A.texMetal, 1.0f, Color{120, 110, 100, 255});
    AddBox({11.5f, 2.75f, 15}, {0.5f, 5.5f, 0.5f}, A.texMetal, 1.0f, Color{120, 110, 100, 255});
    // coberturas bajas
    AddModel("urban/detail-barrier-strong-type-a", {0, 0, -8}, 0, 3.0f, true);
    AddModel("urban/detail-barrier-strong-type-b", {0, 0, 8}, 0, 3.0f, true);
    AddModel("urban/detail-barrier-strong-damaged", {-9, 0, 0}, 90, 3.0f, true);
    AddModel("urban/detail-barrier-strong-type-a", {9, 0, 0}, 90, 3.0f, true);
    // balizas giratorias (flicker < 0 => rotan)
    Vector3 beacons[] = {{-24, 6.0f, -24}, {24, 6.0f, -24}, {-24, 6.0f, 24}, {24, 6.0f, 24}, {0, 6.0f, -24}, {0, 6.0f, 24}};
    for (auto b : beacons) {
        AddBox({b.x, b.y - 0.3f, b.z}, {0.6f, 0.4f, 0.6f}, A.texWhite, 1.0f, Color{255, 40, 30, 255}, false, 1.0f);
        AddLight(b, Color{255, 40, 25, 255}, 2.0f, 13, -1.0f);
    }


    gL->spawns = {{-22, 0, -22}, {22, 0, -22}, {-22, 0, 22}, {22, 0, 22}, {0, 0, -22}, {0, 0, 22}, {-22, 0, -8}, {22, 0, 10}, {-10, 0, -22}, {10, 0, 22}};
    gL->supplyPos = {0, 0, -24.5f};
    gL->supplyYaw = 0;
    gL->playerStart = {0, 0, -4};
    gL->playerYaw = 0;
}

// ---------------------------------------------------------------------
void BuildLevel(Level& L, int index) {
    L = Level();
    gL = &L;
    L.index = index;
    L.def = &LEVEL_DEFS[index];
    L.hasCeiling = false;
    switch (index) {
        case 0: BuildLevel1(); break;
        case 1: BuildLevel2(); break;
        case 2: BuildLevel3(); break;
        default: BuildLevel4(); break;
    }
    // La caja de suministros es solida
    L.colliders.push_back({{L.supplyPos.x - 0.8f, 0, L.supplyPos.z - 0.6f}, {L.supplyPos.x + 0.8f, 1.0f, L.supplyPos.z + 0.6f}});
    // Grilla del campo de flujo
    L.cell = 1.0f;
    L.gridN = (int)ceilf(L.halfSize * 2 / L.cell);
    L.blocked.assign(L.gridN * L.gridN, 0);
    L.dist.assign(L.gridN * L.gridN, 1 << 29);
    for (int gz = 0; gz < L.gridN; gz++)
        for (int gx = 0; gx < L.gridN; gx++) {
            float x = -L.halfSize + (gx + 0.5f) * L.cell, z = -L.halfSize + (gz + 0.5f) * L.cell;
            for (auto& b : L.colliders) {
                if (b.max.y < 0.5f) continue;
                if (x > b.min.x - 0.45f && x < b.max.x + 0.45f && z > b.min.z - 0.45f && z < b.max.z + 0.45f) {
                    L.blocked[gz * L.gridN + gx] = 1;
                    break;
                }
            }
        }
    L.flowTimer = 0;
}

void FreeLevel(Level& L) {
    for (auto m : L.meshes) { UnloadMesh(*m); delete m; }
    for (auto m : L.mats) { RL_FREE(m->maps); delete m; }
    L.meshes.clear();
    L.mats.clear();
    UnloadMesh(L.groundMesh);
    RL_FREE(L.groundMat.maps);
    if (L.hasCeiling) UnloadMesh(L.ceilingMesh);
    L.props.clear();
    L.colliders.clear();
}

// ---------------------------------------------------------------------
//  Dibujo
// ---------------------------------------------------------------------
void DrawLevel(const Level& L, Camera3D cam, float time) {
    DrawMesh(L.groundMesh, L.groundMat, MatrixIdentity());
    if (L.hasCeiling) {
        Material m = L.groundMat;
        MaterialMap maps[12];
        for (int i = 0; i < 12; i++) maps[i] = L.groundMat.maps[i];
        maps[MATERIAL_MAP_DIFFUSE].texture = A.texRock;
        maps[MATERIAL_MAP_DIFFUSE].color = Color{120, 105, 95, 255};
        m.maps = maps;
        DrawMesh(L.ceilingMesh, m, MatrixTranslate(0, L.ceilingY + 0.5f, 0));
    }
    float fogFar = L.def->fogDensity > 0 ? 2.2f / L.def->fogDensity : 1000.0f;
    for (const Prop& p : L.props) {
        Vector3 pos = {p.transform.m12, p.transform.m13, p.transform.m14};
        if (!p.isBox && Vector3Distance(pos, cam.position) > fogFar) continue;  // fuera de la niebla
        if (p.isBox) {
            float e = p.mat->maps[MATERIAL_MAP_EMISSION].value;
            if (e > 0) SetLitEmissive(e * (0.8f + 0.2f * sinf(time * 3.0f)));
            DrawMesh(*p.mesh, *p.mat, p.transform);
            if (e > 0) SetLitEmissive(0.0f);
        } else {
            Model& m = *p.model;
            for (int i = 0; i < m.meshCount; i++) {
                Material& mat = m.materials[m.meshMaterial[i]];
                Color old = mat.maps[MATERIAL_MAP_DIFFUSE].color;
                mat.maps[MATERIAL_MAP_DIFFUSE].color = p.tint;
                DrawMesh(m.meshes[i], mat, MatrixMultiply(m.transform, p.transform));
                mat.maps[MATERIAL_MAP_DIFFUSE].color = old;
            }
        }
    }
}

// ---------------------------------------------------------------------
//  Colision circulo (en el plano XZ) contra cajas AABB.
//  1) punto mas cercano de la caja: q = clamp(p, min, max)
//  2) si |p - q| < r  => empujar p a lo largo de n = (p - q)/|p - q|
// ---------------------------------------------------------------------
bool ResolveCircleVsWorld(const Level& L, Vector3& pos, float r, float height, Vector3* outNormal) {
    bool hit = false;
    for (const BoundingBox& b : L.colliders) {
        if (b.max.y <= pos.y + 0.25f || b.min.y >= pos.y + height) continue;
        G.collisionTests++;
        float qx = Clamp(pos.x, b.min.x, b.max.x);
        float qz = Clamp(pos.z, b.min.z, b.max.z);
        float dx = pos.x - qx, dz = pos.z - qz;
        float d2 = dx * dx + dz * dz;
        if (d2 >= r * r) continue;
        Vector3 n;
        if (d2 > 1e-8f) {
            float d = sqrtf(d2);
            n = {dx / d, 0, dz / d};
            pos.x += n.x * (r - d);
            pos.z += n.z * (r - d);
        } else {  // centro dentro de la caja: salir por el eje de menor penetracion
            float pen[4] = {pos.x - b.min.x, b.max.x - pos.x, pos.z - b.min.z, b.max.z - pos.z};
            int k = 0;
            for (int i = 1; i < 4; i++) if (pen[i] < pen[k]) k = i;
            Vector3 dirs[4] = {{-1, 0, 0}, {1, 0, 0}, {0, 0, -1}, {0, 0, 1}};
            n = dirs[k];
            pos = Vector3Add(pos, Vector3Scale(n, pen[k] + r));
        }
        if (outNormal) *outNormal = n;
        hit = true;
    }
    float lim = L.halfSize - r;
    pos.x = Clamp(pos.x, -lim, lim);
    pos.z = Clamp(pos.z, -lim, lim);
    return hit;
}

// Rayo contra cajas del nivel + suelo (y = 0) + techo
float RaycastWorld(const Level& L, Ray ray, float maxDist, Vector3* hitNormal) {
    float best = maxDist;
    for (const BoundingBox& b : L.colliders) {
        RayCollision c = GetRayCollisionBox(ray, b);
        if (c.hit && c.distance < best && c.distance > 0) {
            best = c.distance;
            if (hitNormal) *hitNormal = c.normal;
        }
    }
    if (ray.direction.y < -1e-4f) {  // plano del suelo: t = -O.y / D.y
        float t = -ray.position.y / ray.direction.y;
        if (t > 0 && t < best) { best = t; if (hitNormal) *hitNormal = {0, 1, 0}; }
    }
    if (L.hasCeiling && ray.direction.y > 1e-4f) {
        float t = (L.ceilingY - ray.position.y) / ray.direction.y;
        if (t > 0 && t < best) { best = t; if (hitNormal) *hitNormal = {0, -1, 0}; }
    }
    return best;
}

bool LineOfSight(const Level& L, Vector3 a, Vector3 b) {
    Vector3 d = Vector3Subtract(b, a);
    float len = Vector3Length(d);
    if (len < 0.01f) return true;
    Ray r = {a, Vector3Scale(d, 1.0f / len)};
    return RaycastWorld(L, r, len) >= len - 0.05f;
}

// ---------------------------------------------------------------------
//  Campo de flujo: BFS desde la celda del jugador. Cada enemigo baja por
//  el gradiente de distancias => vector de direccion hacia el jugador
//  esquivando obstaculos.
// ---------------------------------------------------------------------
static inline bool CellOf(const Level& L, Vector3 p, int& gx, int& gz) {
    gx = (int)floorf((p.x + L.halfSize) / L.cell);
    gz = (int)floorf((p.z + L.halfSize) / L.cell);
    gx = gx < 0 ? 0 : (gx >= L.gridN ? L.gridN - 1 : gx);
    gz = gz < 0 ? 0 : (gz >= L.gridN ? L.gridN - 1 : gz);
    return true;
}

void UpdateFlowField(Level& L, Vector3 target) {
    int N = L.gridN;
    std::fill(L.dist.begin(), L.dist.end(), 1 << 29);
    int tx, tz;
    CellOf(L, target, tx, tz);
    std::queue<int> q;
    L.dist[tz * N + tx] = 0;
    q.push(tz * N + tx);
    const int dx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    const int dz[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    const int cost[8] = {10, 10, 10, 10, 14, 14, 14, 14};
    // BFS con costos 10/14 (aprox. Dijkstra con cola simple, suficiente en grillas)
    while (!q.empty()) {
        int c = q.front(); q.pop();
        int cx = c % N, cz = c / N;
        for (int k = 0; k < 8; k++) {
            int nx = cx + dx[k], nz = cz + dz[k];
            if (nx < 0 || nz < 0 || nx >= N || nz >= N) continue;
            int ni = nz * N + nx;
            if (L.blocked[ni]) continue;
            if (k >= 4 && (L.blocked[cz * N + nx] || L.blocked[nz * N + cx])) continue;  // sin cortar esquinas
            int nd = L.dist[c] + cost[k];
            if (nd < L.dist[ni]) { L.dist[ni] = nd; q.push(ni); }
        }
    }
}

Vector3 FlowDirection(const Level& L, Vector3 pos) {
    int N = L.gridN, gx, gz;
    CellOf(L, pos, gx, gz);
    int best = L.dist[gz * N + gx];
    int bx = gx, bz = gz;
    for (int k = -1; k <= 1; k++)
        for (int j = -1; j <= 1; j++) {
            int nx = gx + j, nz = gz + k;
            if (nx < 0 || nz < 0 || nx >= N || nz >= N || (j == 0 && k == 0)) continue;
            int d = L.dist[nz * N + nx];
            if (d < best) { best = d; bx = nx; bz = nz; }
        }
    if (bx == gx && bz == gz) return {0, 0, 0};
    Vector3 c = {-L.halfSize + (bx + 0.5f) * L.cell, 0, -L.halfSize + (bz + 0.5f) * L.cell};
    Vector3 d = Vector3Subtract(c, Flat(pos));
    return Vector3Normalize(d);
}
