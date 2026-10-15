/**
 * @file futbolito.h
 * @brief Futbolito de mesa contra la CPU (F7.11): el badge acostado, inclinar
 * mueve tus barras y golpear la mesa patea (reglas en games/futbolito.h).
 *
 *  - "Pon el badge sobre la mesa": con |z| ≥ cfg::futbolito::FLAT_MG durante
 *    FLAT_MS toma el cero de la inclinación y empieza. A = jugar con botones
 *    (en el cordón, sin sensor): Izq/Der mueven las barras.
 *  - Partido: un tick por cuadro de la e-paper (app_manager::idle(), al menos
 *    TICK_MS). La inclinación se toma al empezar cada tick; un golpe (click
 *    del acelerómetro) o A en cualquier momento patea en el tick siguiente.
 *    Los LEDs muestran tus barras al instante (led_fx::rods()), blanco al
 *    patear, gol o error en cada gol; cada gol se dibuja con refresco
 *    completo. Levantarlo LIFT_MS pausa (de vuelta a la mesa, sigue).
 *  - Final: marcador, duración y golpes. Sin récords ni estampas (D-21).
 *  - Tutorial: sale solo la primera vez (luego, con Arriba en la pantalla de
 *    la mesa). Pantallas de las reglas y tres retos sobre la cancha con la CPU
 *    quieta: atrapar el balón 3 veces, cruzar el tiro para vencer al portero
 *    y atajar un tiro con rebote. B lo salta, A repite un reto fallido.
 *    futbolito.bin marca que ya se vio.
 *
 * El acelerómetro va en modo juego (100 Hz + click) mientras la app está
 * abierta y power::Hold::Game mientras se juega sin pausa. Logs [futbolito]:
 * semilla y una línea por tick con la entrada (shift, patada), lo que pasó y
 * el balón: basta para repetir el partido en la PC. `game fut [semilla]` lo
 * abre.
 */
#pragma once

#include <stdint.h>

#include "../ui/app_manager.h"

namespace futbolito_app {

/** El próximo partido usa esta semilla (consola, pruebas); 0 = al azar. */
void setSeed(uint32_t seed);

/** El tutorial vuelve a salir al abrir el futbolito (Borrar datos). */
bool resetTutorial();

extern const app_manager::App APP; // "futbolito"

} // namespace futbolito_app
