/**
 * @file qr.h
 * @brief Códigos QR de versión <= 10 con corrección L o M (F2.4).
 *
 * El codificador es qrcodegen de Project Nayuki (MIT), que el core
 * esp32:esp32 3.3.12 ya trae compilado y enlazado (componente
 * espressif__qrcode, API esp_qrcode): no hay código de terceros en el
 * repositorio (D-07). Elige solo el modo (numérico, alfanumérico o bytes), la
 * versión más chica donde cabe el texto y la máscara; si en esa versión cabe
 * una corrección mayor que la pedida, la sube (L -> M -> Q -> H).
 *
 * Tamaño en pantalla: con el margen de 4 módulos, una versión v ocupa
 * 4v + 25 módulos por lado. En el lado corto de la e-paper (122 px) caben a
 * 2 px por módulo hasta la v9 (61 × 2 = 122) y la v10 queda a 1 px; entre las
 * barras de título y de teclas (122 - 2 × 14 = 94 px), a 2 px hasta la v5.
 *
 * Codificar bloquea ~12 ms (v1) a ~96 ms (v10) en el ESP32-S3 a 240 MHz, casi
 * todo en elegir la máscara: hacerlo al abrir la pantalla, no en cada cuadro.
 */
#pragma once

#include <stdint.h>

#include "framebuffer.h"

namespace gfx {
namespace qr {

/** Corrección de errores: recupera ~7 / 15 / 25 / 30 % de los módulos. */
enum class Ecc : uint8_t { Low, Medium, Quartile, High };

constexpr uint8_t MAX_VERSION = 10;
constexpr uint8_t MAX_SIZE = MAX_VERSION * 4 + 17; // 57 módulos por lado
// Margen claro alrededor del código que pide la norma (ISO/IEC 18004).
constexpr uint8_t QUIET_ZONE = 4;

struct Code {
  uint8_t size = 0;   // Módulos por lado (17 + 4 por versión); 0 = vacío
  Ecc ecc = Ecc::Low; // La que quedó: puede ser mayor que la pedida
  // 1 = módulo oscuro; fila por fila, MSB primero, sin relleno entre filas.
  uint8_t modules[(MAX_SIZE * MAX_SIZE + 7) / 8] = {};

  uint8_t version() const { return size == 0 ? 0 : (size - 17) / 4; }
  bool dark(uint8_t x, uint8_t y) const;
};

/**
 * Codifica `text` (UTF-8, terminado en '\0'). false si no cabe en la
 * versión 10 con la corrección pedida; `code` queda vacío.
 */
bool encode(const char *text, Ecc ecc, Code &code);

/**
 * Dibuja `code` centrado en el área (x, y, w, h), con su margen claro, a la
 * escala entera más grande que cabe: módulos oscuros en Black, el resto en
 * White. Devuelve los px por módulo; 0 si no cabe (y no dibuja nada).
 */
int16_t draw(Framebuffer &fb, const Code &code, int16_t x, int16_t y, int16_t w,
             int16_t h);

/** Letra de la corrección: 'L', 'M', 'Q' o 'H'. */
char eccName(Ecc ecc);

} // namespace qr
} // namespace gfx
