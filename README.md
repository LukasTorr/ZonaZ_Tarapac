<p align="center">
  <img src="logo_zona_z.png" width="220" alt="Logo de Zona Z: Tarapacá">
</p>

# ZONA Z: TARAPACÁ

Shooter en primera persona de supervivencia por oleadas, ambientado en la pampa salitrera del norte de Chile.
Proyecto semestral de **Fundamentos Teóricos de Video Juegos** — Universidad de Tarapacá.
Hecho en **C++17** con **[raylib 5.5](https://www.raylib.com/)**.

Eres el último sobreviviente de una oficina salitrera. Una fuga química de la planta convirtió a los
trabajadores en mutantes. Resiste las oleadas, gana **fichas salitreras** y úsalas para desbloquear y mejorar
tus armas a lo largo de 4 zonas, hasta enfrentar a **El Capataz**.

---

## Cómo jugar (sin compilar nada)

1. Descarga el repositorio: botón verde **Code → Download ZIP** (y descomprímelo), o con git:
   ```
   git clone https://github.com/LukasTorr/ZonaZ_Tarapac.git
   ```
2. Abre la carpeta **`bin`** y haz doble clic en **`ZonaZ.exe`**.

> Si Windows muestra *"Windows protegió su PC"* (pasa con cualquier .exe descargado que no está firmado),
> haz clic en **Más información → Ejecutar de todas formas**.

**Requisitos:** Windows 10 u 11 de 64 bits y una tarjeta gráfica con OpenGL 3.3 (cualquier PC de los últimos años,
incluidos los gráficos integrados). No hace falta instalar nada: las librerías necesarias van junto al `.exe`.

> Importante: el `.exe` busca la carpeta **`assets`** en la raíz del proyecto. No muevas `ZonaZ.exe` fuera de la
> carpeta `bin` sin llevarte también `assets`.

## Controles

| Tecla | Acción |
|---|---|
| W A S D | Moverse |
| Ratón | Mirar |
| Clic izquierdo / derecho | Disparar / apuntar |
| R | Recargar |
| 1 2 3 4 / rueda | Cambiar de arma |
| Mantener G | Apuntar granada (soltar para lanzar) |
| Espacio / Shift | Saltar / correr |
| Ctrl (mantener) o C | Agacharse |
| TAB | Tienda: armas, granadas y mejoras (pausa el juego) |
| E / F | Munición / botiquín en la **caja de suministros** del mapa |
| N | Iniciar la siguiente oleada sin esperar |
| F1 | Panel de física (vectores, velocidades, colisiones en vivo) |
| ESC | Pausa: controles, configuración, reiniciar |
| F11 | Pantalla completa |

**Teclas de presentación:** F9 termina la oleada actual · F10 da +5.000 fichas.

## El juego

- **4 niveles** que se desbloquean en orden: Oficina Salitrera → La Mina → Cementerio de la Pampa →
  Planta de Lixiviación (jefe final). El progreso se guarda automáticamente.
- **Seleccionar nivel → PROBAR NIVEL** permite jugar cualquier nivel con la pistola inicial, sin guardar
  progreso (útil para mostrar todos los niveles en la presentación).
- **Tienda (TAB):** desbloquea Escopeta, Rifle y Fusil Pampa; cada arma tiene 4 mejoras independientes
  (daño, cargador, recarga, precisión) de 3 niveles.
- **Caja de suministros:** munición para el arma en la mano (E) y botiquín (F), sin pausar el juego.
- **Sin curación automática:** recuperas +25 de salud al superar cada oleada.
- **Enemigos:** Caminante, Corredor, Tanque, Ánima y El Capataz (lanza rocas con tiro parabólico).
- **Configuración:** volumen, sensibilidad, FOV, invertir eje Y, límite de FPS, pantalla completa, audio 3D.

## Física y matemáticas aplicadas

| Concepto | Dónde se usa |
|---|---|
| Leyes de Newton | Movimiento con aceleración y gravedad; enemigos con fuerza limitada `a = F/m`; impulso de las balas `Δv = J/m` |
| Colisiones | Círculo contra caja (AABB), rayo contra caja y esfera (disparos, cabeza = ×2,5), rebote con restitución |
| Álgebra de vectores | Persecución con vectores unitarios, producto punto (cono de la linterna), producto cruz (base de la cámara), campo de flujo BFS |
| Perspectiva | Cámara en primera persona con FOV configurable y zoom al apuntar; proyección mundo → pantalla |
| Movimiento rotacional | Caída de enemigos como barra rígida `α = (3g/2L)·sin θ`, retroceso como resorte amortiguado, animación por piezas |
| Tiro parabólico | Granadas con trayectoria predicha; el jefe resuelve el ángulo de lanzamiento para alcanzarte |
| Sonido 3D | Cada tipo de mutante tiene su propio sonido, que sale de su posición: atenuación por distancia y paneo izquierda/derecha según la cámara |

## Compilar desde el código

1. Instala **Visual Studio 2022** (o más nuevo) con la carga **"Desarrollo para el escritorio con C++"**.
2. Haz doble clic en **`build.bat`**. Genera `bin\ZonaZ.exe`.

raylib ya viene incluida en `libs/` (no hay que descargarla).

## Estructura

```
assets/      modelos 3D (.glb), texturas, fuentes y sonidos
bin/         ZonaZ.exe listo para ejecutar + librerías de Visual C++
libs/        raylib 5.5 (cabeceras y librería para MSVC)
src/         código fuente del juego
  main.cpp      ventana y bucle principal
  game.cpp      estados, oleadas, tienda, HUD, menús, pantalla de inicio
  player.cpp    jugador, cámara, armas, granadas, mejoras
  enemy.cpp     IA de enemigos, jefe, proyectiles
  level.cpp     los 4 niveles, colisiones, campo de flujo
  fx.cpp        partículas, trazadoras, textos flotantes
  audio3d.cpp   sonido posicional
  assets.cpp    shader de iluminación, modelos, texturas y sonidos por código
  settings.cpp  configuración guardada
tools/       herramientas de desarrollo (inspección de modelos, recorte de audio)
build.bat    script de compilación
```

Opciones de línea de comandos útiles para el desarrollo:
- `ZonaZ.exe --perf 15 medicion.txt` → el jugador corre solo 15 s y se guarda el tiempo de cada cuadro.
- `ZonaZ.exe --exportar-sonidos` → guarda en `sonidos/` todos los sonidos generados por código.

## Créditos y licencias

- **Modelos 3D:** [Kenney](https://www.kenney.nl) — Graveyard Kit, Blaster Kit, Survival Kit y Retro Urban Kit (CC0, dominio público). Licencias en cada carpeta de `assets/`.
- **Fuentes:** Bebas Neue y Roboto Condensed (SIL Open Font License, `assets/fonts/OFL.txt`).
- **Biblioteca:** raylib 5.5 de Ramon Santamaria (licencia zlib, `libs/raylib-5.5_win64_msvc16/LICENSE`).
- **Gemidos de zombie (Caminante y Tanque):** recortados de "Efectos de sonido terroríficos - ZOMBIES" del canal SONIVERSO (uso académico).
- **Sonidos del Corredor, el Ánima y El Capataz:** archivos de audio aportados por el equipo, recortados para el juego (uso académico).
- **Resto de los sonidos, texturas, logo e iluminación:** generados por código en este proyecto.
