/**
 * @file remote.h
 * @brief Control remoto universal "Aprender y repetir" por marcas.
 *
 * Se abre desde Infrarrojo > Control remoto:
 *  - Marcas: las fijas y las propias (services/ir_remote) con cuántos botones
 *    tiene aprendidos cada una, y "+ Agregar marca" (teclado en pantalla)
 *    mientras quepa otra. A abre la marca; A sostenido en una propia la borra
 *    con sus botones (pide confirmación). B sale.
 *  - Botones de la marca (Encender, Vol+, …) con el protocolo que aprendió
 *    cada uno o "(vacío)". ↑/↓ elige; A lo repite (si está vacío, lo
 *    aprende) y A sostenido lo aprende de nuevo; B regresa a las marcas.
 *  - Aprender: "Apunta tu control a la punta de arriba del badge" con el radar
 * en los LEDs. La primera trama del sniffer (ir_link::setObserver) que no es
 *    BugBeam abre la captura; sus repeticiones entran hasta
 *    cfg::remote::MAX_FRAMES tramas o END_MS sin otra, con el silencio medido
 *    entre ellas. Se guarda en el archivo de ese botón de esa marca
 *    (services/ir_remote: reconocido o en crudo). Sin
 *    nada en LEARN_MS, o B, regresa a los botones. Una trama que ya no cabe
 *    descarta la captura entera ("Código muy largo").
 *  - Código leído: protocolo, dirección y comando (ir_protocol::decode()) u
 *    "Otro". A guarda, → envía sin guardar, B pregunta si se descarta para
 *    leer otra vez. Nada se escribe antes de A.
 *  - Enviar: presionar A empieza y soltarlo para (ir_link::startHeld(), como
 *    un control y como la app de Flipper Zero): sostenido, repite con el
 *    ritmo de su protocolo (ir_protocol::encodeRepeat) o, en crudo, la
 *    captura completa tras cfg::remote::RAW_REPEAT_GAP_US. Portadora del
 *    protocolo (38 kHz si no lo reconoce) al ciclo de los códigos de TV; los
 *    LEDs en magenta mientras sale. → aprende el botón de nuevo.
 *  - No regresa al gafete por IDLE_ROOT_MS (holdOpen()): se queda
 *    abierta hasta B, como un control en la mesa.
 *
 * Log `remote …` al aprender, repetir y agregar o borrar una marca, para las
 * pruebas por la consola.
 */
#pragma once

#include <stdint.h>

#include "../ui/app_manager.h"

namespace remote {

extern const app_manager::App APP;

/** Se encadena al observador IR de la consola y la QA (después de qa::init). */
void init();

/**
 * Envía el botón `button` de la marca `brand` como un toque de A en la app
 * o, con `hold`, sostenido hasta ir_link::stopHeld(); false si está vacío o
 * el IR está ocupado.
 */
bool send(uint8_t brand, uint8_t button, bool hold = false);

} // namespace remote
