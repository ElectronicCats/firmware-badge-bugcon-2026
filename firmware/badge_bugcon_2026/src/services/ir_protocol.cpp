/**
 * @file ir_protocol.cpp
 * @brief Decodificadores de los protocolos de control remoto (ver el .h).
 */
#include "ir_protocol.h"

#include <string.h>

#include "../config/badge_config.h"

namespace ir_protocol {

namespace {
// Índices de VARIANTS.
enum : uint8_t {
  NEC,
  NECEXT,
  NEC42,
  NEC42EXT,
  SAMSUNG32,
  RC6,
  RC5,
  RC5X,
  SIRC,
  SIRC15,
  SIRC20,
  KASEIKYO,
  RCA,
  PIONEER,
  SHARP,
  COUNT
};
} // namespace

// Bits de dirección y comando de Flipper (get_protocol_address_length…).
// Portadoras de Flipper salvo Kaseikyo (37 kHz, la de Panasonic; Flipper: 38)
// y RCA (56 kHz, la de sus TVs; Flipper: 38). VERIFICAR con TVs reales.
const Variant VARIANTS[] = {
    {"NEC", 38000, 8, 8},        {"NECext", 38000, 16, 16},
    {"NEC42", 38000, 13, 8},     {"NEC42ext", 38000, 26, 16},
    {"Samsung32", 38000, 8, 8},  {"RC6", 36000, 8, 8},
    {"RC5", 36000, 5, 6},        {"RC5X", 36000, 5, 7},
    {"SIRC", 40000, 5, 7},       {"SIRC15", 40000, 8, 7},
    {"SIRC20", 40000, 13, 7},    {"Kaseikyo", 37000, 26, 10},
    {"RCA", 56000, 4, 8},        {"Pioneer", 40000, 8, 8},
    {"Sharp", 38000, 5, 8},
};
static_assert(sizeof(VARIANTS) / sizeof(VARIANTS[0]) == COUNT, "");
const size_t VARIANT_COUNT = COUNT;
const Variant UNKNOWN = {"Otro", 38000, 0, 0};

namespace {

// Error relativo máximo de la marca y del periodo marca + espacio del
// encabezado. El TSOP alarga o acorta las marcas hasta ~6 ciclos de
// portadora (~170 µs) y el espacio que sigue al revés, así que el periodo se
// conserva: el espacio de 600 µs de SIRC cambiaría 28 %.
constexpr float HEADER_TOLERANCE = 0.25f;
// Error relativo máximo del periodo de un bit (el 1 dura ≥ 1.5 veces el 0).
constexpr float BIT_TOLERANCE = 0.2f;
// Medio bit de RC5/RC6, tras restar lo que el TSOP alargó la primera marca.
constexpr float HALF_TOLERANCE = 0.45f;

float relError(uint32_t measured, uint32_t expected) {
  const float diff = static_cast<float>(measured) - expected;
  return (diff < 0 ? -diff : diff) / expected;
}

/** Error del encabezado (marca + periodo) o < 0 si no se parece. */
float headerError(const uint16_t *d, size_t n, uint16_t mark, uint16_t space) {
  if (n < 2) {
    return -1;
  }
  const float m = relError(d[0], mark);
  const float p = relError(d[0] + d[1], mark + space);
  return m <= HEADER_TOLERANCE && p <= HEADER_TOLERANCE ? m + p : -1;
}

// Distancia de pulso (el bit va en el espacio) o, con `width`, ancho de pulso
// (en la marca, SIRC). Periodos marca + espacio del 0 y del 1.
enum class Family : uint8_t { Nec, NecRepeat, Samsung, Sirc, Kaseikyo, Rca,
                              Pioneer, Sharp };
struct Pulses {
  Family family;
  uint16_t mark, space; // Encabezado; 0 = sin encabezado (Sharp)
  uint16_t zero, one;
  bool width;
};
constexpr Pulses PULSES[] = {
    {Family::Nec, 9000, 4500, 560 + 560, 560 + 1690, false},
    {Family::NecRepeat, 9000, 2250, 560 + 560, 560 + 1690, false},
    {Family::Samsung, 4500, 4500, 550 + 550, 550 + 1650, false},
    {Family::Sirc, 2400, 600, 600 + 600, 1200 + 600, true},
    {Family::Kaseikyo, 3456, 1728, 432 + 432, 432 + 1296, false},
    {Family::Rca, 4000, 4000, 500 + 1000, 500 + 2000, false},
    {Family::Pioneer, 8500, 4225, 500 + 500, 500 + 1500, false},
    {Family::Sharp, 0, 0, 320 + 680, 320 + 1680, false},
};

/** Bits LSB primero (el primero que llega en el bit 0). */
bool readPulses(const Pulses &p, const uint16_t *d, size_t n, uint64_t &value,
                uint8_t &bits) {
  size_t i = p.mark ? 2 : 0;
  // Un espacio que no es bit cierra la trama, como el min_split_time de
  // Flipper: RCA repite tras ~8 ms, menos que cfg::ir::FRAME_GAP_US.
  for (size_t j = i + 1; j < n; j += 2) {
    if (d[j] > 2 * p.one) {
      n = j;
      break;
    }
  }
  if (n <= i || (n - i) % 2 == 0) {
    return false; // Termina en marca
  }
  // Distancia: cada bit es marca + espacio y cierra una marca final.
  // Ancho: el último bit no lleva espacio (se toma el del 0).
  const size_t count = p.width ? (n - i + 1) / 2 : (n - i - 1) / 2;
  if (count > 64) {
    return false;
  }
  value = 0;
  for (size_t b = 0; b < count; ++b, i += 2) {
    const uint32_t period =
        d[i] + (i + 1 < n ? d[i + 1] : static_cast<uint32_t>(p.zero / 2));
    const float zero = relError(period, p.zero);
    const float one = relError(period, p.one);
    if ((one < zero ? one : zero) > BIT_TOLERANCE) {
      return false;
    }
    value |= static_cast<uint64_t>(one < zero) << b;
  }
  bits = static_cast<uint8_t>(count);
  return true;
}

uint8_t byteAt(uint64_t v, unsigned i) { return (v >> (8 * i)) & 0xFF; }

Message message(uint8_t variant, uint32_t address, uint32_t command,
                bool repeat = false) {
  return {&VARIANTS[variant], address, command, repeat};
}

/** Como el interpret() de cada protocolo en Flipper. */
bool interpret(Family f, uint64_t v, uint8_t bits, Message &out) {
  switch (f) {
  case Family::Nec:
    if (bits == 32) {
      const uint8_t a = byteAt(v, 0), ai = byteAt(v, 1);
      const uint8_t c = byteAt(v, 2), ci = byteAt(v, 3);
      out = a == static_cast<uint8_t>(~ai) && c == static_cast<uint8_t>(~ci)
                ? message(NEC, a, c)
                : message(NECEXT, v & 0xFFFF, (v >> 16) & 0xFFFF);
      return true;
    }
    if (bits == 42) {
      const uint32_t a = v & 0x1FFF, ai = (v >> 13) & 0x1FFF;
      const uint32_t c = (v >> 26) & 0xFF, ci = (v >> 34) & 0xFF;
      out = a == (~ai & 0x1FFF) && c == (~ci & 0xFF)
                ? message(NEC42, a, c)
                : message(NEC42EXT, a | ai << 13, c | ci << 8);
      return true;
    }
    return false;
  case Family::NecRepeat: // 9000/2250 y la marca final
    out = message(NEC, 0, 0, true);
    return bits == 0;
  case Family::Samsung:
    if (bits == 1 && v == 1) { // Código de repetición: 4500/4500 y un 1
      out = message(SAMSUNG32, 0, 0, true);
      return true;
    }
    out = message(SAMSUNG32, byteAt(v, 0), byteAt(v, 2));
    return bits == 32 && byteAt(v, 0) == byteAt(v, 1) &&
           byteAt(v, 2) == static_cast<uint8_t>(~byteAt(v, 3));
  case Family::Sirc:
    if (bits != 12 && bits != 15 && bits != 20) {
      return false;
    }
    out = message(bits == 12 ? SIRC : bits == 15 ? SIRC15 : SIRC20,
                  (v >> 7) & ((1u << (bits - 7)) - 1), v & 0x7F);
    return true;
  case Family::Kaseikyo: {
    if (bits != 48) {
      return false;
    }
    uint8_t d[6];
    for (unsigned i = 0; i < 6; ++i) {
      d[i] = byteAt(v, i);
    }
    const uint8_t vendorXor = d[0] ^ d[1];
    if ((d[2] & 0x0F) != ((vendorXor & 0x0F) ^ (vendorXor >> 4)) ||
        d[5] != (d[2] ^ d[3] ^ d[4])) {
      return false;
    }
    const uint32_t vendor = d[1] << 8 | d[0];
    const uint32_t id = d[4] >> 6;
    out = message(KASEIKYO,
                  id << 24 | vendor << 8 | (d[2] >> 4) << 4 | (d[3] & 0x0F),
                  (d[3] >> 4) | (d[4] & 0x3F) << 4);
    return true;
  }
  case Family::Rca: {
    const uint32_t a = v & 0xF, c = (v >> 4) & 0xFF;
    out = message(RCA, a, c);
    return bits == 24 && a == (~(v >> 12) & 0xF) && c == (~(v >> 16) & 0xFF);
  }
  case Family::Pioneer: { // 32 bits y, a veces, uno de paro
    const uint8_t a = byteAt(v, 0), c = byteAt(v, 2);
    out = message(PIONEER, a, c);
    return (bits == 32 || bits == 33) &&
           byteAt(v, 1) == static_cast<uint8_t>(~a) &&
           byteAt(v, 3) == static_cast<uint8_t>(~c);
  }
  case Family::Sharp: {
    // Dirección 5, comando 8, expansión 1 y verificación 0; la segunda trama
    // lleva el comando, la expansión y la verificación invertidos.
    if (bits != 15) {
      return false;
    }
    const uint32_t check = (v >> 13) & 0x3;
    const uint32_t command = (v >> 5) & 0xFF;
    out = message(SHARP, v & 0x1F, check == 0x1 ? command : command ^ 0xFF);
    return check == 0x1 || check == 0x2;
  }
  }
  return false;
}

/**
 * Niveles por medio bit (1 = marca) de los tiempos, de `t` µs cada uno.
 * `stretch`: lo que el TSOP alargó las marcas (y acortó los espacios),
 * medido en una marca de largo conocido.
 */
size_t halves(const uint16_t *d, size_t n, float t, float stretch,
              uint8_t *out, size_t max) {
  size_t count = 0;
  for (size_t i = 0; i < n; ++i) {
    const float us = d[i] + (i % 2 == 0 ? -stretch : stretch);
    const int units = static_cast<int>(us / t + 0.5f);
    const float error = us - units * t;
    if (units < 1 || units > 3 || (error < 0 ? -error : error) >
                                      HALF_TOLERANCE * t) {
      return 0;
    }
    for (int k = 0; k < units; ++k) {
      if (count == max) {
        return 0;
      }
      out[count++] = i % 2 == 0;
    }
  }
  return count;
}

/** Bits de Manchester: cada par de medios bits distintos; el bit es `pick`. */
bool manchester(const uint8_t *h, size_t bits, unsigned pick, uint32_t &out) {
  out = 0;
  for (size_t i = 0; i < bits; ++i) {
    if (h[2 * i] == h[2 * i + 1]) {
      return false;
    }
    out = out << 1 | h[2 * i + pick]; // MSB primero
  }
  return true;
}

// RC5: inicio 1, inicio 2 (0 = RC5X), toggle, dirección 5, comando 6. 1 =
// espacio y marca: el espacio del primer bit no se ve.
bool decodeRc5(const uint16_t *d, size_t n, Message &out) {
  constexpr float T = 889;
  uint8_t h[28] = {0};
  // La primera marca dura 1 o 2 medios bits: lo que sobra es del TSOP.
  const float first = n > 0 ? d[0] : 0;
  const float stretch = first - (first < 1.5f * T ? T : 2 * T);
  const size_t count = halves(d, n, T, stretch, h + 1, sizeof(h) - 1) + 1;
  uint32_t bits;
  if (count < 27 || !manchester(h, 14, 1, bits) || !(bits >> 13 & 1)) {
    return false; // El último 0 (marca y espacio) pierde su espacio
  }
  // Como Flipper: RC5X solo cambia el nombre, el comando sigue en 6 bits.
  out = message(bits >> 12 & 1 ? RC5 : RC5X, (bits >> 6) & 0x1F, bits & 0x3F);
  return true;
}

// RC6 modo 0: líder 6 + 2 medios bits, inicio 1, modo 3, toggle de doble
// largo, dirección 8 y comando 8. 1 = marca y espacio.
bool decodeRc6(const uint16_t *d, size_t n, Message &out) {
  constexpr float T = 444.44f;
  uint8_t h[44] = {0};
  const size_t count =
      n > 2 ? halves(d + 2, n - 2, T, d[0] - 6 * T, h, sizeof(h)) : 0;
  uint32_t head, data;
  if (count < 43 || !manchester(h, 4, 0, head) || head != 0x8 ||
      h[8] != h[9] || h[10] != h[11] || h[8] == h[10] ||
      !manchester(h + 12, 16, 0, data)) {
    return false; // El último 1 (marca y espacio) pierde su espacio
  }
  out = message(RC6, data >> 8, data & 0xFF);
  return true;
}

/** Largo de la primera trama: hasta el primer silencio entre tramas. */
size_t firstFrame(const uint16_t *d, size_t n) {
  for (size_t i = 1; i < n; i += 2) {
    if (d[i] >= cfg::ir::FRAME_GAP_US) {
      return i;
    }
  }
  return n;
}

} // namespace

Message decode(const uint16_t *d, size_t n) {
  n = firstFrame(d, n);
  // El encabezado más parecido decide el protocolo, como el preámbulo de
  // Flipper: Pioneer (8500/4225) también pasaría como NEC.
  const Pulses *nearest = nullptr;
  float nearestError = 3; // > el error máximo de un encabezado
  for (const Pulses &p : PULSES) {
    const float error = p.mark ? headerError(d, n, p.mark, p.space) : -1;
    if (error >= 0 && error < nearestError) {
      nearest = &p;
      nearestError = error;
    }
  }
  Message m;
  const float rc6 = headerError(d, n, 2666, 889);
  if (rc6 >= 0 && rc6 < nearestError) {
    nearest = nullptr;
    if (decodeRc6(d, n, m)) {
      return m;
    }
  }
  // Si no valida, puede ser uno sin encabezado: la primera marca de RC5 o
  // de Sharp alargada por el TSOP se parece a la de otro protocolo.
  for (const Pulses &p : PULSES) {
    uint64_t value;
    uint8_t bits;
    if ((&p == nearest || p.mark == 0) && readPulses(p, d, n, value, bits) &&
        interpret(p.family, value, bits, m)) {
      return m;
    }
  }
  if (decodeRc5(d, n, m)) {
    return m;
  }
  return {&UNKNOWN, 0, 0, false};
}

const Variant *byName(const char *name) {
  for (const Variant &v : VARIANTS) {
    if (strcmp(v.name, name) == 0) {
      return &v;
    }
  }
  return nullptr;
}

} // namespace ir_protocol
