/**
 * @file ir_receiver.h
 * @brief Receptor IR TSOP34436 (36 kHz) en IO17.
 *
 * El TSOP ya demodula la portadora: su salida es activa en bajo mientras
 * recibe ráfaga. Una ISR en ambos flancos guarda la duración de cada
 * intervalo (marca, espacio, marca...) en µs. Cuando pasa
 * cfg::ir::FRAME_GAP_US sin flancos, update() cierra la trama y publica
 * EventType::IrFrameReceived con el número de duraciones.
 *
 * Este módulo NO decodifica protocolos (NEC, RC5...): entrega tiempos
 * crudos para que una capa superior los interprete.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ir_receiver {

/** Configura el pin y habilita la captura. */
bool init();

/** Habilita o deshabilita la captura (p. ej. mientras se transmite). */
void setEnabled(bool enabled);

/** Cierra tramas por silencio y publica el evento. Registrar en el scheduler.
 */
void update();

/**
 * Copia la trama lista y libera el búfer para la siguiente.
 * @param durationsUs  Destino: duraciones alternadas, empezando por una marca.
 * @param maxLength    Capacidad de `durationsUs`.
 * @return Duraciones copiadas (0 si no hay trama lista).
 */
size_t readFrame(uint16_t *durationsUs, size_t maxLength);

} // namespace ir_receiver
