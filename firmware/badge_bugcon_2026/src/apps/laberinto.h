/**
 * @file laberinto.h
 * @brief Laberinto: inclina el badge y la pelotita rueda una celda por
 * cuadro de la e-paper; esquiva los hoyos y llega a la meta (reglas en
 * games/maze.h).
 *
 *  - Niveles: los abiertos, con sus estrellas; llegar a la meta abre el
 *    siguiente (laberinto.bin). B en cualquier otra pantalla vuelve aquí.
 *  - "Sostén el badge quieto": en la mano o en la mesa, con la pantalla más o
 *    menos hacia arriba, quieto cfg::maze::SETTLE_MS: toma el cero de X/Y en
 *    esa postura y empieza (al empezar un nivel, no antes de READ_MS, para
 *    leer las instrucciones). A = jugar con las flechas (sin sensor).
 *  - Nivel: un tick por cuadro (app_manager::idle(), al menos TICK_MS). La
 *    pelotita avanza hacia la inclinación (o la flecha presionada) y se
 *    detiene al enderezar; la flecha en pantalla marca a dónde va. Los LEDs
 *    muestran la dirección al instante (led_fx::tilt()), blanco al chocar,
 *    error al caer en un hoyo (de vuelta a la salida) y gol en la meta. Caer
 *    y empezar un nivel van con refresco completo. A o ponerlo de lado
 *    LIFT_MS pausa; al quedar quieto de nuevo, retoma con el cero nuevo.
 *  - Meta: estrellas contra el par (el camino más corto), ticks y caídas;
 *    A = siguiente nivel. Se guarda solo aquí, nunca a mitad del nivel.
 *
 * El acelerómetro va en modo juego (100 Hz) mientras la app está abierta y
 * power::Hold::Game mientras se juega sin pausa. Logs [laberinto]: el cero y
 * una línea por tick con la dirección, los eventos y la pelotita, para
 * repetir el nivel en la PC. `game lab [nivel]` lo abre.
 */
#pragma once

#include <stdint.h>

#include "../ui/app_manager.h"

namespace laberinto_app {

/**
 * Al abrir, empieza en este nivel (1..LEVEL_COUNT) aunque esté cerrado;
 * 0 = la lista de niveles.
 */
void setLevel(uint8_t level);

/** Borra laberinto.bin (Ajustes → Borrar progreso). */
bool resetProgress();

extern const app_manager::App APP; // "laberinto"

} // namespace laberinto_app
