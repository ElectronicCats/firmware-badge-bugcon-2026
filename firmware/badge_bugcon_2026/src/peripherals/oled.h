/**
 * @file oled.h
 * @brief OLED SSD1306 de 128x64 por I²C (cfg::oled).
 *
 * No es parte de la PCB: es la pantalla de la UI en el DevKit mientras no hay
 * panel e-paper (D-03), y sirve con un SAO que traiga una. Si no responde,
 * init() regresa false y el badge sigue sin ella (patrón MODULES[]).
 *
 * El cuadro se recibe en el formato de gfx::Framebuffer (filas, MSB primero,
 * 1 = píxel encendido) y se convierte a las páginas de la SSD1306 al enviarlo.
 *
 * Dos formas de enviar un cuadro:
 *  - writeFrame(): bloquea ~25 ms a 400 kHz (consola de bring-up);
 *  - startFrame(): una página (128 B, ~3 ms) por cada update(), para que la
 *    UI no detenga el loop (§3.1). El búfer debe seguir vivo hasta que
 *    busy() sea false.
 * init(), writeFrame() y setPower() cancelan el envío en curso.
 */
#pragma once

#include <stdint.h>

namespace oled {

/** Inicializa en cfg::oled::ADDRESS; false si no hay SSD1306. */
bool init();

/** Igual, en otra dirección (consola: `oled [addr]`). */
bool init(uint8_t address);

/** true si el último init() recibió ACK. */
bool isPresent();

/** Enciende o apaga el panel (la RAM se conserva). */
bool setPower(bool on);

/** true = todos los píxeles encendidos ignorando la RAM (prueba de QA). */
bool setAllOn(bool on);

/** Envía un cuadro completo y regresa al terminar. */
bool writeFrame(const uint8_t *frame);

/** Empieza a enviar un cuadro; update() lo termina página por página. */
bool startFrame(const uint8_t *frame);

/** true mientras quedan páginas por enviar. */
bool busy();

/** Envía la siguiente página. Registrar en el scheduler (periodo 0). */
void update();

} // namespace oled
