/**
 * @file ir_protocol.h
 * @brief Decodifica un código IR capturado (control remoto universal): da el
 * protocolo, la dirección y el comando con los mismos nombres y números que
 * la app Infrarrojo de Flipper Zero (lib/infrared de su firmware).
 *
 * El sniffer entrega la envolvente que deja el TSOP, sin la portadora: para
 * repetir el código hay que adivinarla, y sale de la variante reconocida.
 * Si ninguna valida la trama, UNKNOWN ("Otro"): se repite en crudo a 38 kHz,
 * la portadora más común (Flipper hace lo mismo con una señal cruda).
 *
 * Se decodifica la primera trama (hasta el primer silencio de
 * cfg::ir::FRAME_GAP_US). Igual que Flipper: datos LSB primero, dirección y
 * comando de cada variante como los arma su interpret(); RC5 y RC6, MSB
 * primero. A diferencia de Flipper, el bit se decide por el periodo marca +
 * espacio (como BugBeam): el TSOP alarga o acorta la marca hasta ~170 µs y
 * las tolerancias absolutas de ±120 µs fallarían.
 *
 * Sin Arduino: tools/test_ir_codes.py lo compila en la PC contra cada código
 * de services/ir_codes, con distorsión del TSOP y con tramas BugBeam.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ir_protocol {

struct Variant {
  const char *name; // El de Flipper ("NEC", "SIRC15"…); "Otro" si no se reconoce
  uint32_t carrierHz;
  uint8_t addressBits;
  uint8_t commandBits;
};

// En el orden de Flipper (infrared.c), más Sharp (está en TV-Gone).
extern const Variant VARIANTS[];
extern const size_t VARIANT_COUNT;
extern const Variant UNKNOWN;

struct Message {
  const Variant *variant; // &UNKNOWN si ninguna variante valida la trama
  uint32_t address;
  uint32_t command;
  // Código de repetición (NEC 9000/2250/560, Samsung32): sin dirección ni
  // comando, que vienen de la trama anterior.
  bool repeat;
};

/** Protocolo, dirección y comando de los tiempos (marca, espacio, …). */
Message decode(const uint16_t *durations, size_t length);

/** La variante con ese nombre de Flipper, o nullptr. */
const Variant *byName(const char *name);

} // namespace ir_protocol
