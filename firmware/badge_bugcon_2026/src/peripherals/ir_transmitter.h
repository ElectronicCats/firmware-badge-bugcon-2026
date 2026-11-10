/**
 * @file ir_transmitter.h
 * @brief Transmisor IR (LED D5 conmutado por Q3) en IO18, sobre RMT.
 *
 * El RMT genera los tiempos y la portadora por hardware, así que send() no
 * bloquea: copia la secuencia, la entrega al RMT y regresa. update() publica
 * EventType::IrTxDone cuando la última marca sale del LED.
 *
 * La portadora es configurable (36 kHz para BugBeam y el TSOP34436; 38, 40 o
 * 56 kHz para los códigos de TV). setCarrier(0) la quita y el pin sale
 * con la envolvente: sirve para el DevKit, donde un puente IO18 -> IO17 lleva
 * la señal al RX sin el TSOP que la demodula.
 *
 * Nota de hardware: R12 = 330 Ω limita el LED a ~6 mA, así que el alcance
 * será corto (§12, punto 11 del documento de conexiones).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ir_transmitter {

/** Reserva un canal RMT TX con la portadora de cfg::ir y deja el LED apagado.
 */
bool init();

/**
 * Frecuencia de la portadora en Hz; 0 = sin portadora (envolvente, solo para
 * el puente del DevKit). `duty` = fracción del ciclo con el LED encendido
 * (cfg::ir::CARRIER_DUTY o TV_CARRIER_DUTY). No cambia una transmisión en
 * curso. false (sin cambiar nada) si hay una transmisión en curso, `hz` no
 * es 0 ni está en cfg::ir::CARRIER_MIN_HZ…MAX_HZ o `duty` no está en (0, 1].
 */
bool setCarrier(uint32_t hz, float duty);
uint32_t carrier();

/**
 * Empieza a enviar una secuencia de tiempos en µs, alternando marca/espacio
 * y empezando por marca. No bloquea: la secuencia se copia, así que el búfer
 * se puede reutilizar al regresar. Las duraciones de más de 32767 µs se
 * parten solas. false si no está listo, si hay otra transmisión en curso o si
 * la secuencia no cabe (cfg::ir::MAX_PULSES). Con `trailingSpaceUs`, un
 * silencio más al final (IrTxDone llega después de él): así una repetición
 * sale con su periodo exacto aunque el loop tarde en mandarla.
 */
bool send(const uint16_t *durationsUs, size_t length,
          uint32_t trailingSpaceUs = 0);

/** Hay una transmisión en curso. */
bool busy();

/**
 * Transmisiones iniciadas desde el encendido o un reset, de cualquier
 * protocolo (sobreviven al deep sleep).
 */
uint32_t sent();

/** Publica IrTxDone al terminar una transmisión. Registrar en el scheduler. */
void update();

} // namespace ir_transmitter
