/**
 * @file app_manager.h
 * @brief Pila de pantallas, tabla de apps, ruteo de botones y barra de estado.
 *
 * Una app es una tabla de funciones (App), igual que MODULES[]: agregar una
 * app es agregar una línea a APPS[] en el .ino. APPS[0] es la raíz (home) y
 * nunca sale de la pila. Las apps se abren por nombre con open(), así que no
 * se incluyen entre sí.
 *
 * Eventos: los botones, el movimiento y los golpes del modo juego (Tap)
 * llegan solo a la app de arriba; el movimiento no cuenta como
 * actividad para IDLE_ROOT_MS. Si su
 * onEvent() regresa false, se aplica lo de siempre: B = atrás y B sostenido =
 * regresar a la raíz. CardChanged (mi estampa cambió por USB o la consola)
 * redibuja la pantalla.
 *
 * Reposo: tras cfg::ui::IDLE_ROOT_MS sin botones se regresa a la raíz (el
 * gafete), y showRoot() la deja en pantalla antes de un sueño de la
 * consola. Así la e-paper siempre se queda con el gafete, aunque se apague
 * con SW1. El deep sleep de services/power solo entra con la raíz en
 * pantalla; una app ocupada (holdAwake) lo impide.
 *
 * Respuesta inmediata (< 50 ms): al presionar un botón se enciende su
 * LED con led_fx::tap() antes de pasar el evento a la app y de dibujar. No
 * interrumpe un efecto que ya esté corriendo (el radar de una búsqueda IR, un
 * gol): la app que lo puso ya da su propia respuesta.
 *
 * Dibujo: las apps dibujan tinta negra sobre blanco en la e-paper de 200×200
 * (cfg::epaper). Nada se dibuja en el momento: invalidate() pide un cuadro y
 * update() lo dibuja y lo envía sin bloquear (epaper::show, refresco parcial);
 * los cuadros pedidos mientras la pantalla refresca se juntan en uno. El
 * primer cuadro de la raíz tras otra pantalla (o tras cambiar la estampa) es
 * completo, para que el gafete no quede con fantasmas.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "../core/events.h"
#include "../gfx/framebuffer.h"
#include "../peripherals/buttons.h"

namespace app_manager {

/** Rectángulo de la pantalla donde dibuja la app (sin la barra de estado). */
struct Area {
  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;
};

/**
 * Todas las funciones son opcionales (nullptr). onEnter() se llama al abrir
 * la app y onExit() al cerrarla; mientras otra la tapa no recibe nada.
 */
struct App {
  const char *name; // Corto y sin espacios: open(), consola y logs
  // Hora, IR y pilas arriba: en toda pantalla con título. false = pantalla
  // completa (gafete, juegos, Luces, Herramientas y su Marco, QA, teclado).
  bool statusBar;
  void (*onEnter)();
  void (*onExit)();
  // true = la app atendió el evento (B ya no regresa).
  bool (*onEvent)(const Event &event);
  void (*draw)(gfx::Framebuffer &fb, const Area &area);
  // Solo la app de arriba, cada cfg::ui::POLL_PERIOD_MS (tiempos, animación).
  void (*tick)();
};

/**
 * Registra la tabla (apps[0] = raíz), se suscribe a los eventos y abre la
 * raíz. La tabla debe vivir todo el programa.
 */
bool init(const App *const *apps, size_t count);

/** Abre la app `name` de la tabla encima de la actual; false si no existe. */
bool open(const char *name);

/** Abre una app que no está en la tabla (p. ej. un diálogo de otra app). */
bool push(const App &app);

/**
 * Abre un aviso (resultado IR, estampa especial, invitación): si arriba ya
 * hay otro aviso, este espera a que se cierre, así salen de uno en uno y en
 * el orden en que llegaron. Un aviso que ya está arriba o esperando no se
 * repite. false si no cabe. Regresar a la raíz descarta los que esperan.
 */
bool notify(const App &app);

/** Cierra la app de arriba (la raíz no se cierra). */
void pop();

/** Regresa a la raíz. */
void popToRoot();

/**
 * Regresa a la raíz y la dibuja ya con un refresco completo, esperando a que
 * termine (aunque la UI esté en pausa; bloquea ~2 s): la última imagen antes
 * de dormir o apagar. false si no hay pantalla.
 */
bool showRoot();

/** Como showRoot(), pero con la app de arriba (el aviso de pilas bajas). */
bool showNow();

/** Apps abiertas; at(0) es la raíz y at(depth() - 1) la de arriba. */
size_t depth();
const App *at(size_t index);

/**
 * Pide redibujar la pantalla. full = ese cuadro con refresco completo (limpia
 * los fantasmas; ~1.5 s): el futbolito lo pide en cada gol.
 */
void invalidate(bool full = false);

/**
 * Lo último que pidió la app ya está en la pantalla (o no hay pantalla): no
 * hay cuadro pendiente ni en camino, ni la UI está en pausa. Marca el ritmo
 * de las animaciones de los juegos (game::Frames): en la e-paper cada
 * cuadro es un refresco parcial y no deben encolarse.
 */
bool idle();

/**
 * Cuenta como actividad: la app de arriba lo llama en su tick() para no
 * regresar a la raíz por IDLE_ROOT_MS mientras el usuario está en otro lado
 * (p. ej. en el teléfono con el Wi-Fi de apps/wifi_setup).
 */
void holdOpen();

/**
 * El botón está presionado según los eventos (también los que simula la
 * consola con `key`). Para combinaciones como A+B (modo rápido IR).
 */
bool isHeld(buttons::Id id);

/**
 * Pausa la UI: no atiende botones, no enciende LEDs ni dibuja. La consola de
 * bring-up la pausa mientras una prueba usa los botones, los LEDs o la
 * pantalla; al reanudar se reinicializa la pantalla y se redibuja.
 */
void setPaused(bool paused);
bool paused();

// Barra de estado. Hasta que existan services/power e ir_link,
// los fija la consola (`ui bat|ir`).
/** Batería estimada 0-100; -1 = desconocida (sin icono). */
void setBattery(int8_t percent);
/** Puerto IR activo (icono "IR"). */
void setIrActive(bool active);

// Reloj: la hora del sistema del ESP32-S3, que sigue contando en
// light y deep sleep y tras un reset, no tras quitar la energía. No hay zona
// horaria: se guarda ya en hora local (`TIME` por USB). Hasta fijarla, la
// barra muestra "--:--". Sin USB, el sueño cuenta con el oscilador RC del RTC
// (VERIFICAR la deriva en la PCB); con USB no se duerme y cuenta el cristal.
/** Hora del día conservando la fecha (sin fecha: el día E). Consola. */
void setClock(uint8_t hours, uint8_t minutes);
/** Segundos desde 1970 en hora local; false si es anterior a 2025. */
bool setTime(time_t local);
/** Fecha y hora local; false si el reloj no se ha fijado. */
bool localTime(tm &out);

/**
 * Último cuadro dibujado (para capturas por la consola: `ui shot`).
 */
const gfx::Framebuffer &frame();

struct Stats {
  uint32_t frames;         // Cuadros dibujados
  uint32_t maxDrawUs;      // Peor tiempo de dibujo en el framebuffer
  uint32_t maxFrameMs;     // Peor tiempo de dibujo + envío a la pantalla
  uint32_t lastFeedbackMs; // Evento ButtonPressed publicado → LED encendido
  uint32_t maxFeedbackMs;
  bool display; // Hay pantalla
};
Stats stats();

/**
 * Tiempo con cada app de la tabla de init() arriba, desde el encendido
 * o un reset: sobrevive al deep sleep (cuyo tiempo no es de ninguna app) e
 * incluye el light sleep. Los diálogos que no están en la tabla (push())
 * cuentan como la app que los abrió. Con el consumo de cada app medido con un
 * perfilador da su perfil de energía.
 */
struct AppTime {
  const char *name;
  uint32_t ms;
};
size_t appCount();
AppTime appTime(size_t index);

/** Tick de la app y dibujo pendiente. Registrar en el scheduler. */
void update();

} // namespace app_manager
