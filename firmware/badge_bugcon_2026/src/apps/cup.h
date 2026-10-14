/**
 * @file cup.h
 * @brief Copa BugCon contra la CPU (F7.4): partido táctico por turnos con una
 * plantilla de 5 estampas del álbum (reglas en games/cup.h).
 *
 *  - Plantilla: se arma sola (el mejor Portero y las 4 estampas con más
 *    estadísticas, mi estampa incluida); arriba/abajo eligen un lugar e
 *    izquierda/derecha cambian quién juega ahí (por estadísticas, de mayor a
 *    menor, y "Suplente" si faltan estampas). Abajo, la fuerza del equipo y
 *    quién ataja. A = jugar.
 *  - Partido: 2 tiempos × 6 jugadas. En cada una se elige la táctica (Atacar,
 *    Presionar, Contragolpe, Parche de seguridad) y A la juega: narración
 *    ("¡GOOOL! de <nickname>", atajadas, cortadas) con la táctica de la CPU,
 *    gol propio o en contra en los LEDs; sigue sola tras
 *    cfg::game::CUP_RESULT_MS o con A.
 *  - Final: resultado y estadísticas del partido (posesión, tiros, atajadas,
 *    cortadas y goleadores).
 *
 * La CPU juega con una plantilla generada por la semilla y nombres de la
 * lista RIVALS. No guarda nada en el flash ni da estampas (D-21 abierta).
 *
 * Cada jugada y el final dejan una línea en el log ([copa]) con todo lo que
 * hace falta para repetir el partido en la PC; `game cup [semilla]` lo abre.
 */
#pragma once

#include <stdint.h>

#include "../ui/app_manager.h"

namespace cup_app {

/** El próximo partido usa esta semilla (consola, pruebas); 0 = al azar. */
void setSeed(uint32_t seed);

extern const app_manager::App APP; // "copa"

} // namespace cup_app
