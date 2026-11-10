/**
 * @file settings.h
 * @brief App "Ajustes" del menú: borrar el progreso o todos los datos.
 *
 *  - Borrar progreso: los récords de los juegos (games.bin) y todas las
 *    estampas del álbum (album.bin), especiales y de retos incluidas, y los
 *    tiros de N3 recibidos (chal.bin).
 *  - Borrar datos: lo mismo y además mi estampa (card::reset(): nickname,
 *    villa, posición, stats, handle y avatar), como sale de fábrica. La
 *    identidad (dorsal y K_dev en NVS) y las imágenes del gafete se quedan.
 *
 * Las dos piden confirmación: pantalla con lo que se borra y LEDs en rojo
 * (led_fx Error en bucle). Se borra solo con A sostenida (ButtonLongPress,
 * como borrar todo en el teclado de Mi Estampa) presionada ya en esa
 * pantalla; B, B sostenido o el regreso al gafete por inactividad cancelan
 * sin tocar nada. El resultado se ve en la lista y en el log ([ajustes]).
 */
#pragma once

#include "../ui/app_manager.h"

namespace settings {
extern const app_manager::App APP; // "settings"

/** Aplica el brillo de LEDs guardado (después de storage::init). */
bool init();
} // namespace settings
