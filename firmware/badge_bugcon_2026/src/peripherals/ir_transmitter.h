/**
 * @file ir_transmitter.h
 * @brief Transmisor IR (LED D5 conmutado por Q3) en IO18.
 *
 * No está en la lista original de componentes pero sí en el esquema
 * (bloque INFRARED/TX). Genera la portadora de 36 kHz con LEDC para que
 * dos badges puedan comunicarse con su TSOP34436.
 *
 * Nota de hardware: R12 = 330 Ω limita el LED a ~6 mA, así que el alcance
 * será corto (§12, punto 11 del documento de conexiones).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ir_transmitter {

/** Configura LEDC con la portadora y deja el LED apagado. */
bool init();

/** Portadora encendida (marca) o apagada (espacio). */
void setCarrier(bool on);

/**
 * Envía una secuencia de tiempos crudos, alternando marca/espacio y
 * empezando por marca. BLOQUEANTE: pensado para tramas cortas.
 */
bool sendRaw(const uint16_t *durationsUs, size_t length);

} // namespace ir_transmitter
