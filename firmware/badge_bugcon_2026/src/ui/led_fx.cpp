/**
 * @file led_fx.cpp
 * @brief Efectos de LEDs calculados a partir del tiempo transcurrido.
 *
 * Cada efecto es una función pura de (t, índice): no guarda estado entre
 * cuadros, así que un cuadro perdido no lo desfasa. Las posiciones usan punto
 * fijo de 8 bits (256 = un LED) para que el movimiento sea suave con 6 LEDs.
 */
#include "led_fx.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../peripherals/leds.h"

namespace led_fx {
namespace {

using leds::Color;

constexpr size_t N = cfg::leds::COUNT;
constexpr int32_t ONE = 256; // Un LED en punto fijo

constexpr Color OFF = {0, 0, 0};
constexpr Color GREEN = {0, 255, 0};
constexpr Color WHITE = {255, 255, 255};
constexpr Color RED = {255, 0, 0};
constexpr Color IR_RED = {255, 0, 64};
constexpr Color BLUE = {0, 64, 255};
constexpr Color YELLOW = {255, 160, 0};
// Zonas del medidor por LED: verde, amarillo y rojo al final.
constexpr Color METER_COLORS[] = {GREEN, GREEN, YELLOW, YELLOW, RED, RED};
static_assert(sizeof(METER_COLORS) / sizeof(METER_COLORS[0]) == N,
              "un color por LED");
constexpr Color TRICOLOR[] = {GREEN, WHITE, RED};
// Bandera en espejo desde las orillas: NEO1..NEO6 = rojo, blanco, verde,
// verde, blanco, rojo.
constexpr Color FLAG[] = {RED, WHITE, GREEN, GREEN, WHITE, RED};
static_assert(sizeof(FLAG) / sizeof(FLAG[0]) == N, "un color por LED");

constexpr const char *NAMES[] = {"off",   "wave", "radar", "goal",
                                 "error", "load", "tap",   "meter",
                                 "morse", "fill", "rods",  "tilt"};
static_assert(sizeof(NAMES) / sizeof(NAMES[0]) ==
                  static_cast<size_t>(Effect::Count),
              "un nombre por efecto");

// Tiempos de cada efecto en ms.
constexpr uint32_t WAVE_PERIOD_MS = 1200;  // Una pasada de la ola
constexpr int32_t WAVE_TAIL = 3;           // Largo de la estela en LEDs
constexpr uint32_t RADAR_PERIOD_MS = 1000; // Ida y vuelta
constexpr int32_t RADAR_WIDTH = 384;       // Medio ancho del punto (1.5 LEDs)
constexpr uint32_t GOAL_FLASH_MS = 1600;
constexpr uint32_t GOAL_STEP_MS = 100;
constexpr uint32_t GOAL_FADE_MS = 800;
constexpr uint32_t ERROR_BLINK_MS = 150;
constexpr uint32_t ERROR_BLINKS = 3;
constexpr uint32_t LOADING_PERIOD_MS = 1500;
constexpr uint32_t TAP_MS = 200;
constexpr uint32_t KICK_FLASH_MS = 120; // Barras en blanco al patear

Effect effect = Effect::None;
uint32_t startedAt = 0;
uint8_t userBrightness = cfg::leds::DEFAULT_BRIGHTNESS;
uint8_t tapLed = 0;
Color tapColor = WHITE;
uint8_t meterLevel = 0;
const char *morseText = "";
Color fillColor = WHITE;
uint8_t rodsPosition = 0;
bool rodsKick = false;
uint8_t tiltDir = 0;
bool tiltBump = false;

// Morse internacional de A a Z: '.' = punto, '-' = raya.
constexpr const char *MORSE[26] = {
    ".-",   "-...", "-.-.", "-..",  ".",   "..-.", "--.",  "....", "..",
    ".---", "-.-",  ".-..", "--",   "-.",  "---",  ".--.", "--.-", ".-.",
    "...",  "-",    "..-",  "...-", ".--", "-..-", "-.--", "--.."};

// Recorre `text` en unidades: punto 1, raya 3, 1 entre símbolos, 3 entre
// letras y 7 entre palabras. `on` = la unidad `at` cae en un punto o raya.
// Devuelve el total de unidades.
uint32_t morseWalk(const char *text, uint32_t at, bool &on) {
  uint32_t unit = 0;
  on = false;
  for (const char *c = text; *c != '\0'; ++c) {
    const char letter = toupper(*c);
    if (letter < 'A' || letter > 'Z') {
      unit += 4; // 3 de la letra anterior + 4 = 7
      continue;
    }
    for (const char *s = MORSE[letter - 'A']; *s != '\0'; ++s) {
      const uint32_t length = *s == '-' ? 3 : 1;
      on |= at >= unit && at < unit + length;
      unit += length + 1;
    }
    unit += 2; // 1 del último símbolo + 2 = 3
  }
  return unit;
}

Color shown[N] = {};
uint8_t shownBrightness = 0;
bool dirty = false; // Forzar el envío aunque el cuadro no cambie
Stats counters = {};

Color dim(Color c, int32_t level) {
  level = constrain(level, 0, 255);
  return {static_cast<uint8_t>(c.r * level / 255),
          static_cast<uint8_t>(c.g * level / 255),
          static_cast<uint8_t>(c.b * level / 255)};
}

// Llena `out` con el cuadro del instante t; false = el efecto ya terminó.
bool render(Effect fx, uint32_t t, Color (&out)[N]) {
  switch (fx) {
  case Effect::Wave: {
    // La cabeza avanza de 0 a N + estela para que la cola también salga.
    const int32_t head = static_cast<int32_t>(t % WAVE_PERIOD_MS) *
                         (N + WAVE_TAIL) * ONE / WAVE_PERIOD_MS;
    const Color color = TRICOLOR[(t / WAVE_PERIOD_MS) % 3];
    for (size_t i = 0; i < N; ++i) {
      const int32_t d = head - static_cast<int32_t>(i) * ONE;
      if (d >= 0 && d < WAVE_TAIL * ONE) {
        out[i] = dim(color, 255 - d * 255 / (WAVE_TAIL * ONE));
      }
    }
    return true;
  }
  case Effect::Radar: {
    const int32_t span = (N - 1) * ONE;
    const int32_t phase =
        static_cast<int32_t>(t % RADAR_PERIOD_MS) * 2 * span / RADAR_PERIOD_MS;
    const int32_t pos = phase <= span ? phase : 2 * span - phase;
    for (size_t i = 0; i < N; ++i) {
      const int32_t d = abs(static_cast<int32_t>(i) * ONE - pos);
      out[i] = dim(IR_RED, 255 - d * 255 / RADAR_WIDTH);
    }
    return true;
  }
  case Effect::Goal:
    if (t < GOAL_FLASH_MS) {
      // Destellos: la bandera fija, encendida y apagada a cada paso.
      if ((t / GOAL_STEP_MS) % 2 == 0) {
        memcpy(out, FLAG, sizeof(FLAG));
      }
      return true;
    }
    if (t < GOAL_FLASH_MS + GOAL_FADE_MS) {
      const int32_t level = 255 - (t - GOAL_FLASH_MS) * 255 / GOAL_FADE_MS;
      for (Color &pixel : out) {
        pixel = dim(GREEN, level);
      }
      return true;
    }
    return false;
  case Effect::Error:
    if (t >= 2 * ERROR_BLINK_MS * ERROR_BLINKS) {
      return false;
    }
    if ((t / ERROR_BLINK_MS) % 2 == 0) {
      for (Color &pixel : out) {
        pixel = RED;
      }
    }
    return true;
  case Effect::Loading: {
    const size_t lit = (t % LOADING_PERIOD_MS) * (N + 1) / LOADING_PERIOD_MS;
    for (size_t i = 0; i < lit; ++i) {
      out[i] = BLUE;
    }
    return true;
  }
  case Effect::Tap:
    if (t >= TAP_MS) {
      return false;
    }
    out[tapLed] = dim(tapColor, 255 - t * 255 / TAP_MS);
    return true;
  case Effect::Meter: {
    // 1 LED en 0 (se ve al presionar) a N en 255, en punto fijo.
    const int32_t fill = ONE + meterLevel * (N - 1) * ONE / 255;
    for (size_t i = 0; i < N; ++i) {
      const int32_t lit = fill - static_cast<int32_t>(i) * ONE;
      out[i] = dim(METER_COLORS[i], lit * 255 / ONE);
    }
    return true;
  }
  case Effect::Morse: {
    bool on = false;
    const uint32_t unit = t / cfg::leds::MORSE_UNIT_MS;
    if (unit >= morseWalk(morseText, unit, on)) {
      return false;
    }
    if (on) {
      for (Color &pixel : out) {
        pixel = WHITE;
      }
    }
    return true;
  }
  case Effect::Fill:
    for (Color &pixel : out) {
      pixel = fillColor;
    }
    return true;
  case Effect::Rods: {
    const Color color = rodsKick && t < KICK_FLASH_MS ? WHITE : GREEN;
    out[rodsPosition] = color;
    out[rodsPosition + 1] = color;
    return true;
  }
  case Effect::Tilt: {
    if (tiltDir == 0 || tiltDir > 4) {
      return true;
    }
    // Vistos de frente van en dos filas: arriba 3 2 1 y abajo 4 5 6
    // (índices 2 1 0 / 3 4 5). Se enciende el lado hacia el que se inclina.
    constexpr uint8_t MASK[] = {0, 0b000111, 0b111000, 0b001100, 0b100001};
    static_assert(N == 6, "MASK es para las dos filas de 3");
    const Color color = tiltBump && t < KICK_FLASH_MS ? WHITE
                        : tiltDir == 1                ? BLUE
                        : tiltDir == 2                ? YELLOW
                                                      : GREEN;
    for (size_t i = 0; i < N; ++i) {
      if (MASK[tiltDir] & (1u << i)) {
        out[i] = color;
      }
    }
    return true;
  }
  default:
    return false;
  }
}

// Brillo del cuadro: el del usuario, o menos si la corriente estimada rebasa
// MAX_CURRENT_MA. Misma escala que leds::show(): v * (brillo + 1) / 256.
uint8_t limitBrightness(const Color (&frame)[N], uint16_t &estimatedMa) {
  uint32_t sum = 0;
  for (size_t i = 0; i < N; ++i) {
    sum += frame[i].r + frame[i].g + frame[i].b;
  }
  uint32_t level = userBrightness;
  const uint32_t budget = cfg::leds::MAX_CURRENT_MA * 255u * 256u;
  if (sum * cfg::leds::CHANNEL_MA * (level + 1) > budget) {
    level = budget / (sum * cfg::leds::CHANNEL_MA);
    level = level > 0 ? level - 1 : 0;
  }
  estimatedMa = sum * cfg::leds::CHANNEL_MA * (level + 1) / (256u * 255u);
  return level;
}

} // namespace

const char *name(Effect fx) {
  const size_t index = static_cast<size_t>(fx);
  return index < static_cast<size_t>(Effect::Count) ? NAMES[index] : "?";
}

void play(Effect fx) {
  if (fx == Effect::None || fx >= Effect::Count) {
    stop();
    return;
  }
  effect = fx;
  startedAt = millis();
  dirty = true;
  update(); // Primer cuadro de inmediato: respuesta < 50 ms
}

void tap(uint8_t index, Color color) {
  tapLed = index % N;
  tapColor = color;
  play(Effect::Tap);
}

void meter(uint8_t level) {
  if (effect != Effect::Meter) {
    effect = Effect::Meter;
    startedAt = millis();
    dirty = true;
  }
  meterLevel = level;
  update(); // Solo envía si el cuadro cambió
}

uint32_t morse(const char *text) {
  morseText = text;
  play(Effect::Morse);
  bool on = false;
  return morseWalk(text, 0, on) * cfg::leds::MORSE_UNIT_MS;
}

void fill(Color color) {
  fillColor = color;
  play(Effect::Fill);
}

void rods(uint8_t position, bool kick) {
  if (effect != Effect::Rods || kick) {
    effect = Effect::Rods;
    startedAt = millis();
    rodsKick = kick;
    dirty = true;
  }
  rodsPosition = min<uint8_t>(position, N - 2);
  update(); // Solo envía si el cuadro cambió
}

void tilt(uint8_t dir, bool bump) {
  if (effect != Effect::Tilt || bump) {
    effect = Effect::Tilt;
    startedAt = millis();
    tiltBump = bump;
    dirty = true;
  }
  tiltDir = dir;
  update(); // Solo envía si el cuadro cambió
}

void stop() {
  effect = Effect::None;
  leds::clear();
  leds::show();
  memset(shown, 0, sizeof(shown));
  counters.estimatedMa = 0;
  counters.led0 = OFF;
}

Effect current() { return effect; }

void setBrightness(uint8_t value) {
  userBrightness = min(value, cfg::leds::MAX_BRIGHTNESS);
  dirty = true;
}

uint8_t brightness() { return userBrightness; }

Stats stats() { return counters; }

void update() {
  if (effect == Effect::None) {
    return;
  }
  const uint32_t begin = micros();
  Color frame[N] = {};
  if (!render(effect, millis() - startedAt, frame)) {
    stop();
    return;
  }
  uint16_t estimatedMa = 0;
  const uint8_t level = limitBrightness(frame, estimatedMa);
  if (dirty || level != shownBrightness ||
      memcmp(frame, shown, sizeof(frame)) != 0) {
    for (size_t i = 0; i < N; ++i) {
      leds::setPixel(i, frame[i]);
    }
    leds::setBrightness(level);
    leds::show();
    memcpy(shown, frame, sizeof(frame));
    shownBrightness = level;
    dirty = false;
    ++counters.frames;
    counters.estimatedMa = estimatedMa;
    counters.frameBrightness = level;
    counters.led0 = frame[0];
  }
  counters.maxUpdateUs =
      max(counters.maxUpdateUs, static_cast<uint32_t>(micros() - begin));
}

} // namespace led_fx
