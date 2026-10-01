/**
 * @file leds.h
 * @brief Cadena de 6 LEDs direccionables WS2812E-1313 (D6..D11) en IO21.
 *
 * Usa el periférico RMT del ESP32-S3 a través de la API del core de
 * Arduino (rmtInit / rmtWrite), sin bibliotecas de terceros.
 *
 * Modelo de uso: se modifica un búfer en RAM (setPixel, fill, clear) y
 * show() lo envía a la cadena. El brillo global se aplica en show(),
 * por lo que el búfer conserva los colores originales.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace leds {

struct Color {
  uint8_t r;
  uint8_t g;
  uint8_t b;
};

/** Configura el canal RMT y apaga todos los LEDs. */
bool init();

/** Número de LEDs de la cadena. */
size_t count();

void setPixel(size_t index, Color color);
void fill(Color color);
void clear();

/** Brillo global 0-255 (aplicado en show()). */
void setBrightness(uint8_t brightness);

/** Transmite el búfer a la cadena. Bloquea ~200 µs. */
bool show();

} // namespace leds
