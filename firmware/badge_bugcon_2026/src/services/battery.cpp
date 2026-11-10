/**
 * @file battery.cpp
 * @brief Implementación del indicador de pilas por software.
 */
#include "battery.h"

#include <Arduino.h>

#include "../ui/app_manager.h"
#include "../utils/log.h"
#include "power.h"
#include "storage.h"

namespace battery {
namespace {

constexpr const char *TAG = "pilas";
constexpr const char *FILE_NAME = "battery.bin";
constexpr uint16_t FORMAT = 1;
constexpr size_t STATES = static_cast<size_t>(power::State::Count);
static_assert(sizeof(cfg::battery::STATE_UA) / sizeof(uint32_t) == STATES,
              "una corriente por estado de power::State");
constexpr uint32_t UAMS_PER_UAH = 3600000; // µA·ms en 1 µAh

uint32_t consumed = 0;
uint32_t savedAt = 0; // `consumed` al guardar por última vez
uint64_t pendingUams = 0;
int8_t shown = -1;
// Tiempo de power::timeInMs() ya contado. En la memoria RTC, como ese tiempo:
// el que corre dormido (deep sleep) o entre dos resets se suma al despertar.
RTC_DATA_ATTR uint32_t counted[STATES] = {};

bool save() {
  const bool ok = storage::save(FILE_NAME, FORMAT, &consumed, sizeof(consumed));
  if (ok) {
    savedAt = consumed;
  } else {
    LOG_E(TAG, "no se pudo guardar");
  }
  return ok;
}

void show() {
  const int8_t now = levelFor(consumed);
  if (now != shown) { // setBattery() redibuja: solo si cambia el icono
    shown = now;
    app_manager::setBattery(now);
  }
}

} // namespace

bool init() {
  uint16_t version = 0;
  if (storage::load(FILE_NAME, version, &consumed, sizeof(consumed)) !=
          static_cast<int32_t>(sizeof(consumed)) ||
      version != FORMAT) {
    consumed = 0; // Badge nuevo o sistema de archivos borrado: pilas nuevas
  }
  savedAt = consumed;
  update();
  LOG_I(TAG, "consumido %lu uAh, nivel %d",
        static_cast<unsigned long>(consumed), static_cast<int>(shown));
  return true;
}

void update() {
  for (size_t i = 0; i < STATES; ++i) {
    const uint32_t total = power::timeInMs(static_cast<power::State>(i));
    pendingUams +=
        static_cast<uint64_t>(total - counted[i]) * cfg::battery::STATE_UA[i];
    counted[i] = total;
  }
  consumed += static_cast<uint32_t>(pendingUams / UAMS_PER_UAH);
  pendingUams %= UAMS_PER_UAH;
  if (consumed - savedAt >= cfg::battery::SAVE_STEP_UAH) {
    save();
  }
  show();
}

bool reset() { return setConsumedUah(0); }

bool setConsumedUah(uint32_t uah) {
  update(); // Lo corrido hasta ahora no debe sumarse después
  consumed = uah;
  pendingUams = 0;
  show();
  return save();
}

uint32_t consumedUah() { return consumed; }

int8_t level() { return levelFor(consumed); }

} // namespace battery
