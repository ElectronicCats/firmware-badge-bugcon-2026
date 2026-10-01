/**
 * @file ir_transmitter.cpp
 * @brief Portadora IR con LEDC (core Arduino-ESP32 3.x).
 */
#include "ir_transmitter.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../utils/log.h"

namespace ir_transmitter {
namespace {

constexpr uint8_t RESOLUTION_BITS = 8;
bool ready = false;

} // namespace

bool init() {
  ready = ledcAttach(cfg::pins::IR_TX, cfg::ir::CARRIER_HZ, RESOLUTION_BITS);
  if (!ready) {
    LOG_E("ir_tx", "ledcAttach falló");
    return false;
  }
  setCarrier(false);
  return true;
}

void setCarrier(bool on) {
  if (ready) {
    ledcWrite(cfg::pins::IR_TX, on ? cfg::ir::CARRIER_DUTY : 0);
  }
}

bool sendRaw(const uint16_t *durationsUs, size_t length) {
  if (!ready || durationsUs == nullptr) {
    return false;
  }
  for (size_t i = 0; i < length; ++i) {
    setCarrier(i % 2 == 0);
    delayMicroseconds(durationsUs[i]);
  }
  setCarrier(false);
  return true;
}

} // namespace ir_transmitter
