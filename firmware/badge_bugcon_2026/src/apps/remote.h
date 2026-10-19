/**
 * @file remote.h
 * @brief Control remoto universal "Aprender y repetir" (F8.4).
 *
 * Se abre desde Infrarrojo > Control remoto: una lista de
 * cfg::remote::BUTTONS botones, cada uno con el protocolo que aprendió (o
 * "vacío").
 *  - ↑/↓ elige el botón; A lo repite (si está vacío, lo aprende) y A
 *    sostenido lo aprende de nuevo.
 *  - Aprender: "Apunta el control al badge" con el radar en los LEDs. La
 *    primera trama del sniffer (F3.7, ir_link::setObserver) que no es
 *    BugBeam abre la captura; sus repeticiones entran hasta
 *    cfg::remote::MAX_FRAMES tramas o END_MS sin otra, con el silencio medido
 *    entre ellas. Se guarda en remote<n>.bin tal cual (en crudo) y
 *    services/ir_protocol pone el nombre y la portadora al repetirlo. Sin
 *    nada en LEARN_MS, o B, regresa a la lista.
 *  - Repetir: ir_link::sendCode() con la portadora del protocolo (38 kHz si
 *    no lo reconoce) al ciclo de los códigos de TV, como TV-Gone.
 *  - No regresa al gafete por IDLE_ROOT_MS (holdOpen(), F11.3): se queda
 *    abierta hasta B, como un control en la mesa.
 *
 * Log `remote …` al aprender y al repetir, para las pruebas por la consola.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../ui/app_manager.h"

namespace remote {

extern const app_manager::App APP;

/** Se encadena al observador IR de la consola y la QA (después de qa::init). */
void init();

/**
 * Tiempos del botón `button` (cfg::remote::MAX_DURATIONS como máximo) en
 * `out`; 0 si está vacío o el archivo no es válido.
 */
size_t load(uint8_t button, uint16_t *out);

/** Repite el botón (lo mismo que A en la app); false si está vacío u ocupado.
 */
bool send(uint8_t button);

/** Borra los botones aprendidos ("Borrar datos" de Ajustes). */
bool reset();

} // namespace remote
