/**
 * @file shared_bus.cpp
 * @brief Implementación del árbitro I²C / SPI.
 */
#include "shared_bus.h"

#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "../utils/log.h"

namespace shared_bus {
namespace {

constexpr const char *TAG = "bus";

SemaphoreHandle_t mutex = nullptr;
Mode mode = Mode::None;

bool switchTo(Mode target) {
  if (target == mode) {
    return true;
  }

  // Liberar los pines del periférico anterior antes de reasignarlos.
  if (mode == Mode::I2C) {
    Wire.end();
  } else if (mode == Mode::SPI) {
    SPI.end();
  }

  bool ok = false;
  if (target == Mode::I2C) {
    ok = Wire.begin(cfg::pins::BUS_SDA, cfg::pins::BUS_SCL,
                    cfg::bus::I2C_FREQ_HZ);
    Wire.setTimeOut(cfg::bus::I2C_TIMEOUT_MS);
  } else if (target == Mode::SPI) {
    // Sin MISO: la e-paper es de solo escritura. El CS lo maneja el driver.
    SPI.begin(cfg::pins::BUS_SCL, -1, cfg::pins::BUS_SDA, -1);
    ok = true;
  }

  mode = ok ? target : Mode::None;
  if (!ok) {
    LOG_E(TAG, "fallo al cambiar a modo %u", static_cast<unsigned>(target));
  }
  return ok;
}

} // namespace

bool init() {
  if (mutex == nullptr) {
    mutex = xSemaphoreCreateMutex();
  }
  return mutex != nullptr;
}

bool acquire(Mode target, uint32_t timeoutMs) {
  if (mutex == nullptr ||
      xSemaphoreTake(mutex, pdMS_TO_TICKS(timeoutMs)) != pdTRUE) {
    LOG_W(TAG, "timeout esperando el bus");
    return false;
  }
  if (!switchTo(target)) {
    xSemaphoreGive(mutex);
    return false;
  }
  return true;
}

void release() { xSemaphoreGive(mutex); }

Mode currentMode() { return mode; }

} // namespace shared_bus
