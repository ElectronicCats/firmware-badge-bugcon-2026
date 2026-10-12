/**
 * @file leds.cpp
 * @brief Implementación WS2812 sobre RMT (1 tick = 100 ns).
 */
#include "leds.h"

#include <Arduino.h>
#include <driver/gpio.h>

#include "../config/badge_config.h"
#include "../utils/log.h"

namespace leds {
namespace {

constexpr const char *TAG = "leds";

constexpr size_t BITS_PER_LED = 24;

// Tiempos WS2812 en ticks de 100 ns (mismos que usa rgbLedWrite() del core).
constexpr uint16_t T0H = 4, T0L = 8; // Bit 0: 0.4 µs alto, 0.8 µs bajo
constexpr uint16_t T1H = 8, T1L = 4; // Bit 1: 0.8 µs alto, 0.4 µs bajo
constexpr uint32_t RESET_US =
    300; // WS2812E necesita >280 µs en bajo entre tramas

Color pixels[cfg::leds::COUNT] = {};
rmt_data_t symbols[cfg::leds::COUNT * BITS_PER_LED];
uint8_t brightness = cfg::leds::DEFAULT_BRIGHTNESS;
uint32_t lastShowUs = 0;
bool ready = false;

uint8_t scale(uint8_t value) {
  return (static_cast<uint16_t>(value) * (brightness + 1)) >> 8;
}

void encodeByte(uint8_t value, rmt_data_t *out) {
  for (int bit = 7; bit >= 0; --bit, ++out) {
    const bool one = value & (1 << bit);
    out->level0 = 1;
    out->duration0 = one ? T1H : T0H;
    out->level1 = 0;
    out->duration1 = one ? T1L : T0L;
  }
}

} // namespace

bool init() {
  // power::deepSleepNow() la retiene en bajo durante el deep sleep.
  gpio_hold_dis(static_cast<gpio_num_t>(cfg::pins::LED_DATA));
  ready = rmtInit(cfg::pins::LED_DATA, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1,
                  cfg::leds::RMT_RESOLUTION_HZ);
  if (!ready) {
    LOG_E(TAG, "rmtInit falló");
    return false;
  }
  clear();
  return show();
}

size_t count() { return cfg::leds::COUNT; }

void setPixel(size_t index, Color color) {
  if (index < cfg::leds::COUNT) {
    pixels[index] = color;
  }
}

void fill(Color color) {
  for (Color &pixel : pixels) {
    pixel = color;
  }
}

void clear() { fill({0, 0, 0}); }

void setBrightness(uint8_t value) { brightness = value; }

bool show() {
  if (!ready) {
    return false;
  }
  // Orden de color del WS2812: G, R, B.
  for (size_t i = 0; i < cfg::leds::COUNT; ++i) {
    rmt_data_t *out = &symbols[i * BITS_PER_LED];
    encodeByte(scale(pixels[i].g), out);
    encodeByte(scale(pixels[i].r), out + 8);
    encodeByte(scale(pixels[i].b), out + 16);
  }

  const uint32_t elapsed = micros() - lastShowUs;
  if (elapsed < RESET_US) {
    delayMicroseconds(RESET_US - elapsed);
  }
  const bool ok = rmtWrite(cfg::pins::LED_DATA, symbols,
                           cfg::leds::COUNT * BITS_PER_LED, RMT_WAIT_FOR_EVER);
  lastShowUs = micros();
  return ok;
}

} // namespace leds
