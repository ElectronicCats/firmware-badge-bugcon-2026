/**
 * @file album.h
 * @brief App Álbum (F5.3), como un álbum de estampas físico:
 *
 *  - Portada ("album"): "Álbum x/N" y las secciones: Todas (un hueco por
 *    dorsal, 1..N), una por selección con cuántas tengo y Especiales (retos y
 *    logros, F5.5). "Sin selección" aparece solo si hay estampas sin ella.
 *    La última fila, "Código QR", abre el QR del álbum (F5.6): la vista
 *    rápida web en un teléfono (album::qrText()).
 *  - Página: cuadrícula de huecos. En Todas, los vacíos muestran su número
 *    con borde punteado y los llenos, borde completo (mi estampa ya viene
 *    pegada: "Tú"). En una selección o en Especiales solo están las que
 *    tengo, por número. Las flechas mueven la selección y pasan de página en
 *    las orillas; izquierda/derecha sostenidas pasan una página completa. A
 *    abre la estampa.
 *  - Estampa: número y selección, nickname grande, posición, rareza y
 *    estadísticas. Izquierda/derecha pasan a la anterior/siguiente que tengo.
 *
 * Los tamaños salen del área: en la OLED (128×64) caben 4×3 huecos con el
 * número; en el panel de D-03 los huecos son más grandes y llevan también el
 * nickname. Nada se anima: cada cambio es un refresco de la e-paper.
 *
 * Aviso ("special"): cuando services/specials pega una estampa especial
 * (F5.5), aparece sobre cualquier pantalla "¡Estampa especial!" (o "¡Reto
 * superado!") con su cara y el gol en los LEDs; A o B lo cierran.
 *
 * El avatar no se dibuja: no viaja por IR (la trama CARD lleva solo los 64 B
 * de la estampa). Los datos vienen de services/album y services/card.
 */
#pragma once

#include "../ui/app_manager.h"

namespace album_app {

/** Se suscribe a SpecialAwarded (aviso de estampa especial). */
bool init();

extern const app_manager::App APP;

} // namespace album_app
