/**
 * @file album.h
 * @brief App Álbum, como un álbum de estampas físico:
 *
 *  - Portada ("album"): "Álbum x/N" y las secciones: Todas (un hueco por
 *    dorsal, 1..N), una por villa con cuántas tengo y Especiales (retos y
 *    logros). "Sin villa" aparece solo si hay estampas sin ella. Arriba,
 *    "Última: <nickname>" (la estampa de asistente que llegó al final) abre
 *    su estampa directamente.
 *  - Página: cuadrícula de huecos. En Todas, los vacíos muestran su número
 *    con borde punteado y los llenos, borde completo (mi estampa ya viene
 *    pegada: "Tú"). En una villa o en Especiales solo están las que
 *    tengo, por número. Las flechas mueven la selección y pasan de página en
 *    las orillas; izquierda/derecha sostenidas pasan una página completa. A
 *    abre la estampa.
 *  - Estampa: número y villa, nickname grande, posición, rareza y
 *    estadísticas. Izquierda/derecha pasan a la anterior/siguiente que tengo.
 *
 * Los tamaños salen del área: en el panel de 200×200 los huecos llevan el
 * número y el nickname; en un área más chica, solo el número. Nada se anima:
 * cada cambio es un refresco de la e-paper.
 *
 * Aviso ("special"): cuando services/specials pega una estampa especial,
 * aparece sobre cualquier pantalla "¡Estampa especial!" (o "¡Reto
 * superado!") con su cara y el gol en los LEDs; A o B lo cierran.
 *
 * El avatar de un asistente (64x64, llegó por IR después de la estampa) se
 * dibuja en su detalle si existe (services/album_avatars); la trama CARD lleva
 * solo los 64 B de la estampa. Los datos vienen de services/album y
 * services/card.
 */
#pragma once

#include "../ui/app_manager.h"

namespace album_app {

/** Se suscribe a SpecialAwarded (aviso de estampa especial). */
bool init();

extern const app_manager::App APP;

} // namespace album_app
