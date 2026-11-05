/**
 * @file lights.h
 * @brief N1, "trivial": luces para quien nunca ha visto el badge.
 *
 * "Presiona cualquier botón" y cada botón enciende los LEDs:
 *  - D-pad: los 6 LEDs del color de una villa (→/↓ la siguiente, ←/↑ la
 *    anterior; empieza por la de mi estampa) y su nombre en la pantalla;
 *  - A: ola de estadio;
 *  - B: apagar (B sostenido regresa al gafete, como en todas las apps);
 *  - sacudir el badge (cfg::lights): porra, el gol de led_fx.
 *
 * Un gol (la porra o el aviso de "Debut" del primer botón) tapa el color o
 * la ola; al terminar, vuelve lo que había.
 *
 * Se abre en el primer arranque, debajo de la pantalla de bienvenida, hasta
 * que el badge tiene "Debut" (el primer botón, services/specials), y desde el
 * gafete con el D-pad. Al salir apaga sus LEDs; tras cfg::ui::IDLE_ROOT_MS
 * sin botones la UI regresa al gafete, así que no quedan encendidos.
 */
#pragma once

#include "../ui/app_manager.h"

namespace lights {
extern const app_manager::App APP;
} // namespace lights
