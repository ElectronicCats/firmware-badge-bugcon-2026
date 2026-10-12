/**
 * @file power.cpp
 * @brief Implementación de la máquina de estados de energía.
 */
#include "power.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../utils/log.h"
#include "usb_protocol.h"

namespace power {
namespace {

constexpr const char *TAG = "power";

constexpr const char *STATE_NAMES[] = {"ACTIVO", "REPOSO", "SUENO", "USB"};
static_assert(sizeof(STATE_NAMES) / sizeof(STATE_NAMES[0]) ==
                  static_cast<size_t>(State::Count),
              "un nombre por estado");
constexpr const char *HOLD_NAMES[] = {"wifi", "ir"};
static_assert(sizeof(HOLD_NAMES) / sizeof(HOLD_NAMES[0]) ==
                  static_cast<size_t>(Hold::Count),
              "un nombre por hold");

State current = State::Active;
uint8_t holdMask = 0;
uint32_t lastInputAt = 0;
uint32_t enteredAt = 0;
uint32_t timeIn[static_cast<size_t>(State::Count)] = {};

void onInput(const Event &, void *) { lastInputAt = millis(); }

State decide(uint32_t now) {
  if (usb_protocol::hostConnected()) {
    return State::Usb;
  }
  const uint32_t idle = now - lastInputAt;
  if (idle < cfg::power::ACTIVE_MS) {
    return State::Active;
  }
  return idle < cfg::power::ACTIVE_MS + cfg::power::IDLE_TO_SLEEP_MS
             ? State::Idle
             : State::Sleep;
}

} // namespace

bool init() {
  lastInputAt = enteredAt = millis();
  // ButtonLongPress siempre llega después de su ButtonPressed.
  return event_bus::subscribe(EventType::ButtonPressed, onInput) &&
         event_bus::subscribe(EventType::ButtonReleased, onInput) &&
         event_bus::subscribe(EventType::MotionDetected, onInput) &&
         event_bus::subscribe(EventType::IrFrameReceived, onInput);
}

State state() { return current; }

const char *stateName(State state) {
  return state < State::Count ? STATE_NAMES[static_cast<size_t>(state)] : "?";
}

const char *holdName(Hold hold) {
  return hold < Hold::Count ? HOLD_NAMES[static_cast<size_t>(hold)] : "?";
}

void holdAwake(Hold who) { holdMask |= 1u << static_cast<uint8_t>(who); }

void release(Hold who) {
  const uint8_t bit = 1u << static_cast<uint8_t>(who);
  if (holdMask & bit) {
    holdMask &= ~bit;
    lastInputAt = millis(); // ACTIVE_MS cuenta desde que se suelta
  }
}

uint8_t holds() { return holdMask; }

uint32_t idleMs() { return millis() - lastInputAt; }

uint32_t timeInMs(State state) {
  if (state >= State::Count) {
    return 0;
  }
  const uint32_t extra = state == current ? millis() - enteredAt : 0;
  return timeIn[static_cast<size_t>(state)] + extra;
}

void update() {
  const uint32_t now = millis();
  // Con USB tampoco corre el tiempo: al desconectarse empieza en ACTIVO.
  if (holdMask || current == State::Usb) {
    lastInputAt = now;
  }
  const State next = decide(now);
  if (next == current) {
    return;
  }
  LOG_I(TAG, "%s -> %s", stateName(current), stateName(next));
  timeIn[static_cast<size_t>(current)] += now - enteredAt;
  enteredAt = now;
  current = next;
}

} // namespace power
