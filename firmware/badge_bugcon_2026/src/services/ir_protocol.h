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
 * encode() hace el camino de vuelta: un botón reconocido se guarda como
 * protocolo, dirección y comando y se repite con los tiempos del protocolo,
 * sin la distorsión del TSOP.
 *
 * Sin Arduino: tools/test_ir_codes.py lo compila en la PC contra cada código
 * de services/ir_codes, con distorsión del TSOP y con tramas BugBeam.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ir_protocol {

struct Variant {
  const char
      *name; // El de Flipper ("NEC", "SIRC15"…); "Otro" si no se reconoce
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

// Tiempos que encode() escribe como máximo: 2 tramas de Pioneer de 33 bits.
constexpr size_t MAX_ENCODED = 2 * (2 + 2 * 33 + 1) + 1;

/**
 * Tiempos limpios de `m` en `out` (MAX_ENCODED como máximo), como una
 * pulsación corta del control: la trama y las repeticiones mínimas de Flipper
 * (SIRC 3 tramas, Pioneer 2; Sharp, su par). `toggle` es el bit de toggle de
 * RC5 y RC6, que cambia en cada pulsación nueva. 0 si `m` es "Otro" o una
 * repetición. decode() de lo que escribe da `m` otra vez.
 */
size_t encode(const Message &m, bool toggle, uint16_t *out);

/** Lo que se repite mientras se sostiene el botón, tras la pulsación. */
struct Repeat {
  size_t length;          // Tiempos de la repetición; 0 = no se repite
  uint32_t afterPressUs;  // Silencio entre la pulsación y la 1.ª repetición
  uint32_t afterRepeatUs; // Y entre repeticiones
};

/**
 * La repetición de `m` en `out` (MAX_ENCODED como máximo) tras `press` (lo
 * que dio encode()), con el ritmo de tools/ir_codes.py (Pioneer, el de
 * Flipper): NEC, su código de repetición (9000/2250/560) cada 108 ms; SIRC y
 * Pioneer, una trama; los demás, la pulsación completa con el mismo toggle
 * (la TV la toma como el mismo botón sostenido). Los silencios completan el
 * periodo desde el inicio de la última trama, sin el recorte a 65.5 ms de
 * ir_codes: ir_transmitter parte los largos.
 */
Repeat encodeRepeat(const Message &m, bool toggle, const uint16_t *press,
                    size_t pressLength, uint16_t *out);

/** La variante con ese nombre de Flipper, o nullptr. */
const Variant *byName(const char *name);

} // namespace ir_protocol
