/**
 * @file ir_receiver.h
 * @brief Receptor IR TSOP34436 (36 kHz) en IO17.
 *
 * El TSOP ya demodula la portadora: su salida es activa en bajo mientras
 * recibe ráfaga. Una ISR en ambos flancos guarda la duración de cada
 * intervalo (marca, espacio, marca...) en µs. Cuando pasa
 * cfg::ir::FRAME_GAP_US sin flancos, update() cierra la trama y publica
 * EventType::IrFrameReceived con el número de duraciones. Como solo mide
 * tiempos entre flancos, la polaridad no importa: con el puente IO18 -> IO17
 * del DevKit (activo en alto) se lee igual.
 *
 * Por qué una ISR de GPIO y no RMT RX (F3.1): un canal RX del S3 guarda 48
 * símbolos (192 con los 4 bloques) y una trama con estampa lleva ~650; el
 * HAL de Arduino no expone la recepción parcial del IDF. La ISR cuesta poco:
 * el TSOP no pasa de ~1400 ráfagas/s (~2800 flancos/s).
 *
 * Filtro de glitches (H-7): un pulso o hueco de menos de
 * cfg::ir::GLITCH_MAX_US se funde con los intervalos vecinos, como si no
 * hubiera existido.
 *
 * Este módulo NO decodifica protocolos: entrega tiempos crudos para que una
 * capa superior los interprete (services/ir_link).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ir_receiver {

/** Configura el pin y habilita la captura. */
bool init();

/**
 * Habilita o deshabilita la captura (p. ej. mientras se transmite, para no
 * recibir el eco propio). Al habilitar, el siguiente flanco abre una trama.
 */
void setEnabled(bool enabled);
bool enabled();

/**
 * El canal está ocupado: hubo flancos en el último cfg::ir::FRAME_GAP_US
 * (alguien transmite) o hay una trama que update() todavía no publica. Base de
 * "escuchar antes de hablar" en ir_link; loop() no hace light sleep mientras.
 */
bool busy();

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

/**
 * micros() del último flanco de la trama que entregó readFrame(): el
 * silencio entre dos tramas no depende de cuándo las atendió el loop
 * (control remoto universal, F8.4).
 */
uint32_t lastFrameEndUs();

struct Stats {
  uint32_t frames;    // Tramas cerradas
  uint32_t glitches;  // Pulsos o huecos filtrados
  uint32_t overflows; // Tramas recortadas por no caber en el búfer
};
Stats stats();

} // namespace ir_receiver
