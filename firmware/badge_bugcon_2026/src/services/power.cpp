/**
 * @file power.cpp
 * @brief Implementación de la máquina de estados de energía.
 */
#include "power.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <soc/gpio_struct.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../sensors/accelerometer.h"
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

// Despiertan del light sleep al cambiar de nivel (botones a GND, TSOP activo
// en bajo, INT1 activo en alto; con el puente del DevKit IO17 reposa en bajo).
constexpr int8_t WAKE_PINS[] = {
    cfg::pins::BTN_UP,    cfg::pins::BTN_DOWN, cfg::pins::BTN_LEFT,
    cfg::pins::BTN_RIGHT, cfg::pins::BTN_A,    cfg::pins::BTN_B,
    cfg::pins::BTN_BOOT,  cfg::pins::IR_RX,    cfg::pins::ACCEL_INT1};
constexpr size_t WAKE_PIN_COUNT = sizeof(WAKE_PINS) / sizeof(WAKE_PINS[0]);

SleepStats sleepStats_ = {0, 0, 0, -1};
uint32_t pinWokeAt = 0;
bool awaitingInput = false; // Despertó un pin y aún no llega la entrada

void onInput(const Event &, void *) {
  lastInputAt = millis();
  if (awaitingInput) {
    awaitingInput = false;
    sleepStats_.responseMs = static_cast<int32_t>(lastInputAt - pinWokeAt);
  }
}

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

bool lightSleep() {
  const uint32_t now = millis();
  const State next = decide(now); // No espera al siguiente update()
  // Con el bus USB vivo (SOF del host aunque el puerto esté cerrado) no se
  // duerme (R-13): el S3 no despierta por USB y el host esperaría al timer.
  if (holdMask || (next != State::Idle && next != State::Sleep) ||
      Serial.isPlugged() ||
      (awaitingInput && now - pinWokeAt < cfg::power::WAKE_GRACE_MS)) {
    return false;
  }
  awaitingInput = false;

  // gpio_wakeup_enable() cambia el tipo de interrupción a nivel: se guarda el
  // registro de cada pin y la ISR (IR, INT1) se apaga mientras se duerme.
  uint32_t saved[WAKE_PIN_COUNT];
  for (size_t i = 0; i < WAKE_PIN_COUNT; ++i) {
    const int8_t pin = WAKE_PINS[i];
    saved[i] = GPIO.pin[pin].val;
    if (pin == cfg::pins::ACCEL_INT1 && !accelerometer::isPresent()) {
      continue; // Sin sensor, INT1 queda al aire
    }
    GPIO.pin[pin].int_ena = 0;
    gpio_wakeup_enable(static_cast<gpio_num_t>(pin),
                       digitalRead(pin) ? GPIO_INTR_LOW_LEVEL
                                        : GPIO_INTR_HIGH_LEVEL);
  }
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup(cfg::power::LIGHT_SLEEP_MAX_MS * 1000ULL);

  // Rechazado = un pin ya estaba en su nivel de despertar al entrar.
  const bool rejected = esp_light_sleep_start() != ESP_OK;
  const uint32_t woke = millis();

  // Al restaurar, la ISR del pin que despertó corre una vez (su estado quedó
  // marcado): el flanco IR o el movimiento no se pierden.
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  for (size_t i = 0; i < WAKE_PIN_COUNT; ++i) {
    GPIO.pin[WAKE_PINS[i]].val = saved[i];
  }
  ++sleepStats_.sleeps;
  sleepStats_.sleptMs += woke - now;
  if (rejected || esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_GPIO)) {
    ++sleepStats_.pinWakes;
    pinWokeAt = woke;
    awaitingInput = true;
  }
  return true;
}

SleepStats sleepStats() { return sleepStats_; }

} // namespace power
