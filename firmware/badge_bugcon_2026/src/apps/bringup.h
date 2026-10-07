/**
 * @file bringup.h
 * @brief Consola serie de bring-up por bloques (F1.1). Base de la app `qa`
 * (F12.3).
 *
 * Prueba cada periférico en el orden de F1.2 y reporta por el puerto serie.
 * Escribir `help` en el monitor serie para ver los comandos. Cada prueba
 * termina con una línea pensada para scripts (provision.py, F12.4):
 *
 *   RESULT <bloque> PASS|FAIL <detalle>
 *
 * Solo corre una prueba a la vez; las que esperan al operador (botones,
 * confirmación visual, IR) avanzan en update() sin bloquear el loop.
 * Procedimiento completo: firmware/docs/BRINGUP.md.
 */
#pragma once

namespace bringup {

/**
 * Guarda el resultado del init() de un módulo para reportarlo con `info`.
 * El log de arranque se pierde si el monitor serie se conecta tarde (el USB
 * nativo se reenumera en cada reset), así que no se depende de él.
 */
void recordModule(const char *name, bool ok);

/**
 * Se suscribe a los eventos que usan las pruebas y recibe de
 * services/usb_protocol las líneas que no son del protocolo (minúsculas).
 */
bool init();

/** Avanza la prueba activa. Registrar en el scheduler. */
void update();

} // namespace bringup
