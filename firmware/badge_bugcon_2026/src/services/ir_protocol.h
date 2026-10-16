/**
 * @file ir_protocol.h
 * @brief Reconoce el protocolo de un código IR capturado (control remoto
 * universal, F8.4) por su primera marca y su primer espacio.
 *
 * El sniffer entrega la envolvente que deja el TSOP, sin la portadora: para
 * repetir el código hay que adivinarla. Cada protocolo conocido tiene un
 * encabezado (o primer bit) propio; el más cercano dentro de TOLERANCE da el
 * nombre para la pantalla y la portadora con la que se repite. Si ninguno se
 * parece, OTHER: se repite en crudo a 38 kHz, la portadora más común.
 *
 * Sin Arduino: tools/test_ir_codes.py lo compila en la PC contra cada código
 * de services/ir_codes. No hizo falta IRremoteESP8266 (D-07): solo se
 * necesita la portadora, no los datos.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ir_protocol {

struct Protocol {
  const char *name; // Texto corto para la pantalla
  uint32_t carrierHz;
  uint16_t mark;  // Primera marca, µs
  uint16_t space; // Primer espacio, µs
};

// Los tiempos de tools/ir_codes.py. RC5 y Sharp no tienen encabezado: su
// primera marca y su primer espacio dependen de los primeros bits.
constexpr Protocol PROTOCOLS[] = {
    {"NEC", 38000, 9000, 4500}, {"Samsung", 38000, 4500, 4500},
    {"Sony", 40000, 2400, 600}, {"Panasonic", 37000, 3456, 1728},
    {"RC6", 36000, 2666, 889},  {"RCA", 56000, 4000, 4000},
    {"RC5", 36000, 889, 889},   {"RC5", 36000, 1778, 889},
    {"RC5", 36000, 889, 1778},  {"RC5", 36000, 1778, 1778},
    {"Sharp", 38000, 320, 680}, {"Sharp", 38000, 320, 1680},
};
constexpr Protocol OTHER = {"Otro", 38000, 0, 0};
// Error relativo máximo de la marca y del periodo marca + espacio. El TSOP
// alarga o acorta las marcas hasta ~6 ciclos de portadora (~170 µs) y el
// espacio que sigue al revés, así que el periodo se conserva (como en
// BugBeam): el espacio de 600 µs de Sony cambiaría 28 %. La marca de 320 µs
// de Sharp puede quedar fuera y sale como OTHER, con la misma portadora.
constexpr float TOLERANCE = 0.25f;

inline float relError(uint16_t measured, uint16_t expected) {
  const float diff = static_cast<float>(measured) - expected;
  return (diff < 0 ? -diff : diff) / expected;
}

/** El protocolo de los tiempos (marca, espacio, …) o OTHER. */
inline const Protocol &recognize(const uint16_t *durations, size_t length) {
  const Protocol *best = &OTHER;
  float bestError = 2 * TOLERANCE + 1;
  for (const Protocol &p : PROTOCOLS) {
    if (length < 2) {
      break;
    }
    const float mark = relError(durations[0], p.mark);
    const float period =
        relError(durations[0] + durations[1], p.mark + p.space);
    if (mark <= TOLERANCE && period <= TOLERANCE && mark + period < bestError) {
      best = &p;
      bestError = mark + period;
    }
  }
  return *best;
}

} // namespace ir_protocol
