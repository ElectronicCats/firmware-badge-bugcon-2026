/**
 * @file buttons.cpp
 * @brief Implementación de botones con antirrebote por tiempo.
 */
#include "buttons.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"

namespace buttons {
namespace {

constexpr size_t COUNT = static_cast<size_t>(Id::Count);

// Mismo orden que el enum Id.
constexpr int8_t PINS[COUNT] = {cfg::pins::BTN_UP,   cfg::pins::BTN_DOWN,
                                cfg::pins::BTN_LEFT, cfg::pins::BTN_RIGHT,
                                cfg::pins::BTN_A,    cfg::pins::BTN_B,
                                cfg::pins::BTN_BOOT};
constexpr const char *NAMES[COUNT] = {"UP", "DOWN", "LEFT", "RIGHT",
                                      "A",  "B",    "BOOT"};

struct State {
  bool raw;           // Última lectura cruda
  bool stable;        // Estado tras el antirrebote
  bool longReported;  // Ya se publicó ButtonLongPress en esta pulsación
  uint32_t changedAt; // Cuándo cambió la lectura cruda
  uint32_t pressedAt; // Cuándo se confirmó la pulsación
};

State states[COUNT] = {};

} // namespace

bool init() {
  for (int8_t pin : PINS) {
    pinMode(pin, INPUT_PULLUP);
  }
  return true;
}

void update() {
  const uint32_t now = millis();
  for (size_t i = 0; i < COUNT; ++i) {
    State &s = states[i];
    const bool raw = digitalRead(PINS[i]) == LOW; // Activo en bajo

    if (raw != s.raw) {
      s.raw = raw;
      s.changedAt = now;
      continue;
    }

    if (raw != s.stable && now - s.changedAt >= cfg::buttons::DEBOUNCE_MS) {
      s.stable = raw;
      if (raw) {
        s.pressedAt = now;
        s.longReported = false;
        event_bus::publish(EventType::ButtonPressed, i, 0);
      } else {
        event_bus::publish(EventType::ButtonReleased, i, now - s.pressedAt);
      }
    }

    if (s.stable && !s.longReported &&
        now - s.pressedAt >= cfg::buttons::LONG_PRESS_MS) {
      s.longReported = true;
      event_bus::publish(EventType::ButtonLongPress, i, now - s.pressedAt);
    }
  }
}

bool isPressed(Id id) {
  return id < Id::Count && states[static_cast<size_t>(id)].stable;
}

const char *name(Id id) {
  return id < Id::Count ? NAMES[static_cast<size_t>(id)] : "?";
}

} // namespace buttons
