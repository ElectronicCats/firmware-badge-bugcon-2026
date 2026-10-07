/**
 * @file qr.cpp
 * @brief Implementación de los códigos QR sobre esp_qrcode (qrcodegen).
 */
#include "qr.h"

#include <qrcode.h>

namespace gfx {
namespace qr {
namespace {

// esp_qrcode entrega el código a un callback sin contexto, válido solo
// durante la llamada: se copia aquí.
Code *target = nullptr;

void copyModules(esp_qrcode_handle_t handle) {
  Code &code = *target;
  code.size = esp_qrcode_get_size(handle);
  for (uint8_t y = 0; y < code.size; ++y) {
    for (uint8_t x = 0; x < code.size; ++x) {
      if (esp_qrcode_get_module(handle, x, y)) {
        const uint16_t bit = y * code.size + x;
        code.modules[bit / 8] |= 0x80 >> (bit % 8);
      }
    }
  }
}

// La corrección que quedó está en los bits 14 y 13 del formato, enmascarado
// con 0x5412 (1 y 0); su primera copia los pone en (0, 8) y (1, 8).
// Codificación de la norma: L = 1, M = 0, Q = 3, H = 2.
Ecc readEcc(const Code &code) {
  constexpr Ecc FROM_BITS[] = {Ecc::Medium, Ecc::Low, Ecc::High, Ecc::Quartile};
  return FROM_BITS[(!code.dark(0, 8) << 1) | code.dark(1, 8)];
}

} // namespace

bool Code::dark(uint8_t x, uint8_t y) const {
  if (x >= size || y >= size) {
    return false;
  }
  const uint16_t bit = y * size + x;
  return modules[bit / 8] & (0x80 >> (bit % 8));
}

bool encode(const char *text, Ecc ecc, Code &code) {
  code = Code();
  esp_qrcode_config_t config = {};
  config.display_func = copyModules;
  config.max_qrcode_version = MAX_VERSION;
  // Ecc tiene el mismo orden que ESP_QRCODE_ECC_*.
  config.qrcode_ecc_level = static_cast<int>(ecc);
  target = &code;
  const bool ok = esp_qrcode_generate(&config, text) == ESP_OK;
  target = nullptr;
  if (!ok) {
    code = Code();
    return false;
  }
  code.ecc = readEcc(code);
  return true;
}

int16_t draw(Framebuffer &fb, const Code &code, int16_t x, int16_t y, int16_t w,
             int16_t h) {
  const int16_t side = code.size + 2 * QUIET_ZONE;
  const int16_t scale = code.size == 0 ? 0 : (w < h ? w : h) / side;
  if (scale == 0) {
    return 0;
  }
  const int16_t left = x + (w - side * scale) / 2;
  const int16_t top = y + (h - side * scale) / 2;
  fb.fillRect(left, top, side * scale, side * scale, Color::White);
  const int16_t originX = left + QUIET_ZONE * scale;
  const int16_t originY = top + QUIET_ZONE * scale;
  for (uint8_t my = 0; my < code.size; ++my) {
    for (uint8_t mx = 0; mx < code.size; ++mx) {
      if (code.dark(mx, my)) {
        fb.fillRect(originX + mx * scale, originY + my * scale, scale, scale,
                    Color::Black);
      }
    }
  }
  return scale;
}

char eccName(Ecc ecc) { return "LMQH"[static_cast<uint8_t>(ecc)]; }

} // namespace qr
} // namespace gfx
