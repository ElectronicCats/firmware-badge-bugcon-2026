/**
 * @file secrets.cpp
 * @brief Código Konami, comando oculto y Morse de cabeza (N2).
 */
#include "secrets.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/buttons.h"
#include "../sensors/accelerometer.h"
#include "../ui/led_fx.h"
#include "specials.h"

namespace secrets {
namespace {

namespace cs = cfg::secrets;
using buttons::Id;

constexpr Id KONAMI[] = {Id::Up,    Id::Up,   Id::Down,  Id::Down, Id::Left,
                         Id::Right, Id::Left, Id::Right, Id::B,    Id::A};
constexpr size_t KONAMI_LENGTH = sizeof(KONAMI) / sizeof(KONAMI[0]);
size_t konami = 0; // Botones acertados seguidos

// El comando oculto, en Morse.
constexpr const char *MESSAGE = "GOLAZO";

enum class Flip : uint8_t {
  Upright, // Derecho
  Waiting, // De cabeza, aún no UPSIDE_CONFIRM_MS
  Playing, // Morse en los LEDs hasta morseEndsAt
  Done,    // Ya se vio en este volteo
};
Flip flip = Flip::Upright;
uint32_t flippedAt = 0;
uint32_t morseEndsAt = 0;

void onButton(const Event &event, void *) {
  const auto id = static_cast<Id>(event.source);
  if (id == KONAMI[konami]) {
    if (++konami == KONAMI_LENGTH) {
      konami = 0;
      specials::award(specials::Id::Konami);
    }
    return;
  }
  // Un ↑ de más (↑↑↑↓…) no rompe la secuencia.
  konami = id == Id::Up ? (konami == 2 ? 2 : 1) : 0;
}

} // namespace

bool init() { return event_bus::subscribe(EventType::ButtonPressed, onButton); }

void update() {
  accelerometer::Sample s = {};
  if (!accelerometer::read(s)) {
    return; // Sin sensor (DevKit sin `acc sim`)
  }
  const int16_t axes[] = {s.xMg, s.yMg, s.zMg};
  const int32_t g = axes[cs::UPSIDE_AXIS] * cs::UPSIDE_SIGN;
  const uint32_t now = millis();
  // Histéresis: se voltea bajo -UPSIDE_MG y se endereza sobre -UPSIDE_MG / 2.
  if (g > (flip == Flip::Upright ? -cs::UPSIDE_MG : -cs::UPSIDE_MG / 2)) {
    if (flip == Flip::Playing && led_fx::current() == led_fx::Effect::Morse) {
      led_fx::stop();
    }
    flip = Flip::Upright;
    return;
  }
  switch (flip) {
  case Flip::Upright:
    flip = Flip::Waiting;
    flippedAt = now;
    break;
  case Flip::Waiting:
    if (now - flippedAt >= cs::UPSIDE_CONFIRM_MS) {
      morseEndsAt = now + led_fx::morse(MESSAGE);
      flip = Flip::Playing;
    }
    break;
  case Flip::Playing:
    if (static_cast<int32_t>(now - morseEndsAt) >= 0) {
      specials::award(specials::Id::Morse); // Lo vio completo
      flip = Flip::Done;
    }
    break;
  case Flip::Done:
    break;
  }
}

album::Result hiddenCommand() {
  return specials::award(specials::Id::HiddenCommand);
}

} // namespace secrets
