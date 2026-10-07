/**
 * @file oled.cpp
 * @brief Driver mínimo de la SSD1306 sobre shared_bus (modo I²C).
 */
#include "oled.h"

#include <Arduino.h>
#include <Wire.h>

#include "../config/badge_config.h"
#include "../drivers/shared_bus.h"
#include "../utils/log.h"

namespace oled {
namespace {

constexpr const char *TAG = "oled";

constexpr uint8_t CONTROL_CMD = 0x00;  // Siguen comandos
constexpr uint8_t CONTROL_DATA = 0x40; // Siguen datos de RAM
constexpr uint8_t DISPLAY_OFF = 0xAE;
constexpr uint8_t DISPLAY_ON = 0xAF;
constexpr uint8_t ALL_ON = 0xA5;
constexpr uint8_t FROM_RAM = 0xA4;
constexpr uint8_t PAGES = cfg::oled::HEIGHT / 8;
constexpr size_t ROW_BYTES = cfg::oled::WIDTH / 8;

// clang-format off
constexpr uint8_t INIT_SEQUENCE[] = {
    DISPLAY_OFF,
    0xD5, 0x80, // Divisor del reloj
    0xA8, 0x3F, // Multiplex: 64 filas
    0xD3, 0x00, // Sin desplazamiento vertical
    0x40,       // Línea inicial 0
    0x8D, 0x14, // Bomba de carga interna
    0x20, 0x00, // Direccionamiento horizontal
    0xA1, 0xC8, // Columna 0 a la izquierda, fila 0 arriba
    0xDA, 0x12, // Pines COM para 64 filas
    0x81, 0xCF, // Contraste
    0xD9, 0xF1, // Precarga
    0xDB, 0x40, // VCOMH
    0xA6,       // Sin inversión
    FROM_RAM,
    DISPLAY_ON,
};
// clang-format on

uint8_t address = cfg::oled::ADDRESS;
bool present = false;

// Envío en curso de startFrame().
const uint8_t *pending = nullptr;
uint8_t nextPage = 0;

bool write(uint8_t control, const uint8_t *bytes, size_t length) {
  if (!shared_bus::acquire(shared_bus::Mode::I2C)) {
    return false;
  }
  Wire.beginTransmission(address);
  Wire.write(control);
  Wire.write(bytes, length);
  const bool ack = Wire.endTransmission() == 0;
  shared_bus::release();
  return ack;
}

bool command(uint8_t value) { return write(CONTROL_CMD, &value, 1); }

// Una página = 8 filas: cada byte son 8 px verticales de una columna, LSB
// arriba. La ventana se fija en cada página, así que no importa lo que haya
// escrito otro (la consola) entre una página y la siguiente.
bool writePage(const uint8_t *frame, uint8_t page) {
  const uint8_t window[] = {0x21, 0, cfg::oled::WIDTH - 1, 0x22, page, page};
  if (!write(CONTROL_CMD, window, sizeof(window))) {
    return false;
  }
  uint8_t chunk[cfg::oled::CHUNK_BYTES];
  for (size_t column = 0; column < cfg::oled::WIDTH;) {
    for (size_t i = 0; i < sizeof(chunk); ++i, ++column) {
      uint8_t bits = 0;
      for (uint8_t bit = 0; bit < 8; ++bit) {
        const size_t row = page * 8 + bit;
        if (frame[row * ROW_BYTES + column / 8] & (0x80 >> (column % 8))) {
          bits |= 1u << bit;
        }
      }
      chunk[i] = bits;
    }
    if (!write(CONTROL_DATA, chunk, sizeof(chunk))) {
      return false;
    }
  }
  return true;
}

} // namespace

bool init() { return init(cfg::oled::ADDRESS); }

bool init(uint8_t addr) {
  pending = nullptr;
  address = addr;
  present = write(CONTROL_CMD, INIT_SEQUENCE, sizeof(INIT_SEQUENCE));
  return present;
}

bool isPresent() { return present; }

bool setPower(bool on) {
  pending = nullptr;
  return command(on ? DISPLAY_ON : DISPLAY_OFF);
}

bool setAllOn(bool on) { return command(on ? ALL_ON : FROM_RAM); }

bool writeFrame(const uint8_t *frame) {
  pending = nullptr;
  for (uint8_t page = 0; page < PAGES; ++page) {
    if (!writePage(frame, page)) {
      return false;
    }
  }
  return true;
}

bool startFrame(const uint8_t *frame) {
  if (!present || frame == nullptr) {
    return false;
  }
  pending = frame;
  nextPage = 0;
  return true;
}

bool busy() { return pending != nullptr; }

void update() {
  if (pending == nullptr) {
    return;
  }
  if (!writePage(pending, nextPage)) {
    LOG_W(TAG, "sin ACK en la página %u: cuadro descartado", nextPage);
    pending = nullptr;
    return;
  }
  if (++nextPage >= PAGES) {
    pending = nullptr;
  }
}

} // namespace oled
