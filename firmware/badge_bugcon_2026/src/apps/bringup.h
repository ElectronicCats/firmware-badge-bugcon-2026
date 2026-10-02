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

/** Se suscribe a los eventos que usan las pruebas. */
bool init();

/** Lee comandos de la consola y avanza la prueba activa. Registrar en el
 * scheduler. */
void update();

} // namespace bringup
