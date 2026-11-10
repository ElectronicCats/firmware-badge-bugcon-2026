/**
 * @file qa.h
 * @brief App qa de producción y modo "badge dorado".
 *
 * Se entra con A+B presionados al encender o con el comando `QA` del
 * protocolo USB. Prueba guiada, un bloque tras otro, en pantalla y por serie:
 *
 *   btn  presionar y soltar los 7 botones (un botón en corto nunca se suelta)
 *   led  rojo, verde y azul en los 6 LEDs; el operador confirma con A/B
 *   acc  WHO_AM_I y configuración del LIS2DH
 *   epd  reset del panel, tablero en un refresco completo cronometrado (uno
 *        lento o atascado = BUSY/RST defectuoso) y confirmación con A/B
 *   ir   PINGs al badge dorado, que los devuelve: prueba TX y RX (no hay
 *        lectura de VBAT en la PCB, así que no hay prueba de batería)
 *
 * Cada bloque imprime `RESULT qa_<bloque> PASS|FAIL <detalle>` y al final
 * `RESULT qa PASS|FAIL btn=… led=… acc=… epd=… ir=…` (tools/provision.py).
 * En la pantalla final A repite y B sale.
 *
 * Badge dorado (`QA GOLD`): un badge bueno, con este mismo firmware, que
 * devuelve cada PING de QA mientras su pantalla está abierta. Enciende el
 * lazo del IR (ir_link::setLoopback), así que en el DevKit con el puente
 * IO18 -> IO17 y `ir carrier 0` un solo badge es a la vez el probado y el
 * dorado (abrir `QA GOLD` y luego `QA`).
 */
#pragma once

#include "../ui/app_manager.h"

namespace qa {

extern const app_manager::App APP;    // "qa"
extern const app_manager::App GOLDEN; // "qa_gold"

/** Se encadena al observador IR y se suscribe al fin del refresco. */
bool init();

/** Respuestas del badge dorado y hold de energía. Registrar en el scheduler. */
void update();

/**
 * A y B sostenidos cfg::qa::BOOT_HOLD_MS desde ahora (llamar en setup(), tras
 * buttons::init()); espera ese tiempo solo si ambos están presionados.
 */
bool bootCombo();

} // namespace qa
