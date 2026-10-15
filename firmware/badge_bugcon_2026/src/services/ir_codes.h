/**
 * @file ir_codes.h
 * @brief Base de códigos de apagado de TV para TV-Gone (F8.1).
 *
 * Los datos los genera tools/ir_codes.py en ir_codes.cpp: cada código ya
 * viene como tiempos en µs (marca, espacio, …, empezando y terminando con
 * marca; las repeticiones de su protocolo incluidas) con su portadora. Se
 * envía con ir_link::sendCode(), que pone la portadora solo para ese código.
 * El orden de CODES es el de envío. La base es propia (D-12): para agregar
 * una marca se edita la lista del script, no el .cpp.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ir_codes {

// Bits de Code::regions: dónde se venden esas TVs (la app tvgone, F8.2).
constexpr uint8_t AMERICA = 1;
constexpr uint8_t EUROPE = 2;

struct Code {
  const char *brand;    // Texto corto para la pantalla
  const char *protocol; // nec, samsung32, sirc12, rc5, rc6, kaseikyo…
  uint32_t carrierHz;
  const uint16_t *durations;
  uint16_t length;
  uint8_t regions; // AMERICA | EUROPE
};

extern const Code CODES[];
extern const size_t COUNT;

} // namespace ir_codes
