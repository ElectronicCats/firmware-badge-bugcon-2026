/**
 * @file penalty.h
 * @brief Penales contra la CPU (F7.2), en la lista de Juegos (apps/games).
 *
 * Tanda de 5 tiros por lado y muerte súbita (reglas en games/penalty.h).
 * Empieza tirando el jugador y se alternan:
 *  - Tirador: el D-pad elige 1 de 6 zonas; A sostenido llena el medidor en
 *    los LEDs (led_fx::meter) y al soltar se tira con esa potencia. Muy
 *    fuerte = afuera; débil = el portero llega; arriba en una esquina y casi
 *    al máximo = imparable. El portero de la CPU aprende a dónde tira el
 *    jugador (también entre partidas).
 *  - Portero: izquierda/derecha eligen a dónde lanzarse (o quedarse al
 *    centro) y A confirma; el tirador de la CPU tiene una columna favorita
 *    por partida.
 * Cada tiro: 3 cuadros de la trayectoria (refresco parcial, game::Frames) y
 * el resultado con gol o error en los LEDs.
 *
 * Récords en games.bin (§3.2): partidas, ganadas, racha y más atajadas en
 * una tanda, más lo que aprendió el portero. Con cfg::game::GOLDEN_GLOVE_SAVES
 * atajadas en una tanda se gana la estampa Guante de Oro (services/specials).
 *
 * Cada tiro y cada final dejan una línea en el log ([penales]) para las
 * pruebas por serie; `game pen [semilla]` abre el juego con una semilla.
 */
#pragma once

#include <stdint.h>

#include "../games/penalty.h"
#include "../ui/app_manager.h"

namespace penalty_app {

struct Records {
  uint16_t played;
  uint16_t won;
  uint8_t streak; // Ganadas seguidas
  uint8_t bestStreak;
  uint8_t bestSaves;              // Más atajadas en una tanda
  uint8_t seen[penalty::COLUMNS]; // Lo que aprendió el portero (penalty::Cpu)
};

/** Récords (los lee de games.bin la primera vez). */
const Records &records();

/** Borra games.bin y los récords (Ajustes > Borrar progreso). */
bool clearRecords();

/** La próxima tanda usa esta semilla (consola, pruebas); 0 = al azar. */
void setSeed(uint32_t seed);

extern const app_manager::App APP; // "penales"

} // namespace penalty_app
