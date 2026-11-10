/**
 * @file ir_transmitter.cpp
 * @brief Transmisión IR con RMT y portadora por hardware (core Arduino-ESP32
 * 3.x, misma API que peripherals/leds).
 *
 * Cada símbolo RMT lleva dos mitades (nivel + duración de 15 bits). Con
 * 1 tick = 1 µs, una mitad dura hasta 32767 µs; las más largas se parten en
 * varias mitades del mismo nivel. El driver rellena la memoria del canal por
 * interrupción (ping-pong), así que la secuencia puede ser más larga que los
 * 48 símbolos del bloque.
 */
#include "ir_transmitter.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../utils/log.h"

namespace ir_transmitter {
namespace {

constexpr const char *TAG = "ir_tx";

constexpr uint16_t MAX_HALF_TICKS = 0x7FFF;
// Una mitad por duración, más las de partir las largas y la de relleno.
constexpr size_t MAX_SYMBOLS = cfg::ir::MAX_PULSES / 2 + 16;

rmt_data_t symbols[MAX_SYMBOLS];
size_t halves = 0; // Mitades escritas en `symbols`
bool ready = false;
bool sending = false;
uint32_t carrierHz = cfg::ir::CARRIER_HZ;
uint32_t startedAt = 0;
RTC_DATA_ATTR uint32_t sent_ = 0; // Sobrevive al deep sleep (PWR)

bool pushHalf(uint8_t level, uint16_t ticks) {
  if (halves / 2 >= MAX_SYMBOLS) {
    return false;
  }
  rmt_data_t &symbol = symbols[halves / 2];
  if (halves % 2 == 0) {
    symbol.level0 = level;
    symbol.duration0 = ticks;
  } else {
    symbol.level1 = level;
    symbol.duration1 = ticks;
  }
  ++halves;
  return true;
}

} // namespace

bool init() {
  ready = rmtInit(cfg::pins::IR_TX, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1,
                  cfg::ir::RMT_RESOLUTION_HZ) &&
          rmtSetEOT(cfg::pins::IR_TX, LOW) &&
          setCarrier(carrierHz, cfg::ir::CARRIER_DUTY);
  if (!ready) {
    LOG_E(TAG, "no se pudo configurar el RMT");
  }
  return ready;
}

bool setCarrier(uint32_t hz, float duty) {
  if (sending || (hz != 0 && (hz < cfg::ir::CARRIER_MIN_HZ ||
                              hz > cfg::ir::CARRIER_MAX_HZ)) ||
      !(duty > 0.0f && duty <= 1.0f)) {
    return false;
  }
  carrierHz = hz;
  return rmtSetCarrier(cfg::pins::IR_TX, hz != 0, false, hz, duty);
}

uint32_t carrier() { return carrierHz; }

bool send(const uint16_t *durationsUs, size_t length,
          uint32_t trailingSpaceUs) {
  if (!ready || sending || durationsUs == nullptr || length == 0) {
    return false;
  }
  halves = 0;
  const size_t total = length + (length % 2 == 1 && trailingSpaceUs > 0);
  for (size_t i = 0; i < total; ++i) {
    const uint8_t level = i % 2 == 0 ? HIGH : LOW;
    uint32_t remaining = i < length ? durationsUs[i] : trailingSpaceUs;
    while (remaining > 0) {
      const uint16_t ticks = min<uint32_t>(remaining, MAX_HALF_TICKS);
      if (!pushHalf(level, ticks)) {
        return false;
      }
      remaining -= ticks;
    }
  }
  // Símbolo completo: la última mitad, si falta, es 1 µs apagado.
  if (halves % 2 != 0 && !pushHalf(LOW, 1)) {
    return false;
  }
  if (!rmtWriteAsync(cfg::pins::IR_TX, symbols, halves / 2)) {
    return false;
  }
  sending = true;
  startedAt = millis();
  ++sent_;
  return true;
}

bool busy() { return sending; }

uint32_t sent() { return sent_; }

void update() {
  if (sending && rmtTransmitCompleted(cfg::pins::IR_TX)) {
    sending = false;
    event_bus::publish(EventType::IrTxDone, 0, millis() - startedAt);
  }
}

} // namespace ir_transmitter
