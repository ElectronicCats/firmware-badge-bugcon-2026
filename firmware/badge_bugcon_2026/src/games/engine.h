/**
 * @file engine.h
 * @brief Motor de juego mínimo: estados, RNG con semilla,
 * temporizadores sin bloqueo y el ritmo de las animaciones de pantalla.
 *
 * Base de los juegos (penales, Copa, futbolito). Un juego es una app de
 * ui/app_manager: su tick() avanza los estados y los tiempos, su onEvent()
 * atiende los botones y su draw() dibuja el estado actual.
 *
 *  - Nada lee millis(): todo recibe `now` (ms). La app pasa millis(); la
 *    simulación de la Copa y las pruebas en la PC
 *    (tools/test_game_engine.py) pasan su propio reloj. No depende de Arduino.
 *  - Determinista: Rng es PCG32 (pcg-random.org, pcg32_srandom_r), con
 *    aritmética de enteros fija, así que la misma semilla da la misma
 *    secuencia en cualquier badge y en la PC (base de los juegos por IR).
 *  - Pantalla: cada cuadro de una animación es un refresco parcial de la
 *    e-paper (cientos de ms). Frames avanza solo cuando el cuadro anterior ya
 *    llegó a la pantalla (app_manager::idle()) y pasó cfg::game::FRAME_MS:
 *    los cuadros nunca se encolan y la animación dura lo mismo sin importar
 *    lo que tarde el panel. Pocos cuadros (2-3 por jugada) y poca tinta que
 * cambie.
 *  - Lo rápido va en los LEDs (< 30 ms): led_fx::meter() para el medidor de
 *    potencia (con pingPong()) y los efectos de led_fx para celebrar.
 *  - Si una jugada deja al usuario sin tocar botones más de
 *    cfg::ui::IDLE_ROOT_MS, la app llama a app_manager::holdOpen() en tick().
 */
#pragma once

#include <stdint.h>

namespace game {

/**
 * Generador PCG32 (XSH RR, 64 bits de estado). seed() es pcg32_srandom_r:
 * Rng(42, 54) da 0xA15C02B7, 0x7B47F409... como pcg32-demo. `stream` elige
 * una de 2^63 secuencias independientes (p. ej. una por jugada).
 */
class Rng {
public:
  explicit Rng(uint64_t seedValue = 0, uint64_t stream = 0) {
    seed(seedValue, stream);
  }

  void seed(uint64_t seedValue, uint64_t stream = 0) {
    state_ = 0;
    inc_ = (stream << 1) | 1;
    next();
    state_ += seedValue;
    next();
  }

  uint32_t next() {
    const uint64_t old = state_;
    state_ = old * 6364136223846793005ULL + inc_;
    const uint32_t xorshifted =
        static_cast<uint32_t>(((old >> 18) ^ old) >> 27);
    const uint32_t rot = static_cast<uint32_t>(old >> 59);
    return (xorshifted >> rot) | (xorshifted << ((32 - rot) & 31));
  }

  /** Entero uniforme en [0, bound) sin sesgo (pcg32_boundedrand_r). 0 → 0. */
  uint32_t below(uint32_t bound) {
    if (bound == 0) {
      return 0;
    }
    const uint32_t threshold = (0u - bound) % bound;
    for (;;) {
      const uint32_t r = next();
      if (r >= threshold) {
        return r % bound;
      }
    }
  }

  /** true con probabilidad percent/100. */
  bool chance(uint8_t percent) { return below(100) < percent; }

private:
  uint64_t state_ = 0;
  uint64_t inc_ = 1;
};

/** Estado de un juego (un enum) y desde cuándo está en él. */
template <typename E> class State {
public:
  explicit State(E initial = E{}) : value_(initial) {}

  /** Entra a `value`; también al mismo estado, y reinicia su tiempo. */
  void set(E value, uint32_t now) {
    value_ = value;
    since_ = now;
  }
  E get() const { return value_; }
  bool is(E value) const { return value_ == value; }
  /** ms en el estado actual. */
  uint32_t elapsed(uint32_t now) const { return now - since_; }

private:
  E value_;
  uint32_t since_ = 0;
};

/** Temporizador de una vez; las restas de uint32_t aguantan el desborde. */
class Timer {
public:
  void start(uint32_t now, uint32_t durationMs) {
    at_ = now;
    ms_ = durationMs;
    running_ = true;
  }
  void stop() { running_ = false; }
  bool running() const { return running_; }

  /** true una sola vez, en la primera llamada ya vencido; luego se detiene. */
  bool fired(uint32_t now) {
    if (!running_ || now - at_ < ms_) {
      return false;
    }
    running_ = false;
    return true;
  }

  /** ms que faltan; 0 si venció o está detenido. */
  uint32_t remaining(uint32_t now) const {
    const uint32_t e = now - at_;
    return running_ && e < ms_ ? ms_ - e : 0;
  }

  /** Avance de 0 a 255 (255 = vencido o detenido), para animar. */
  uint8_t progress(uint32_t now) const {
    const uint32_t e = now - at_;
    if (!running_ || e >= ms_) {
      return 255;
    }
    return static_cast<uint8_t>(static_cast<uint64_t>(e) * 255 / ms_);
  }

private:
  uint32_t at_ = 0;
  uint32_t ms_ = 0;
  bool running_ = false;
};

/**
 * Animación de pantalla de `count` cuadros. El cuadro 0 se dibuja al
 * empezar; advance() pasa al siguiente cuando la pantalla ya mostró el actual
 * (`shown`, app_manager::idle()) y pasaron `frameMs` desde que se pidió. El
 * último cuadro también dura `frameMs`; después, done().
 */
class Frames {
public:
  void start(uint8_t count, uint32_t now) {
    count_ = count;
    index_ = 0;
    at_ = now;
  }

  /** true = hay un cuadro nuevo que dibujar (app_manager::invalidate()). */
  bool advance(uint32_t now, bool shown, uint32_t frameMs) {
    if (done() || !shown || now - at_ < frameMs) {
      return false;
    }
    at_ = now;
    return ++index_ < count_;
  }

  /** Cuadro a dibujar (el último si ya terminó). */
  uint8_t index() const { return index_ < count_ ? index_ : count_ - 1; }
  uint8_t count() const { return count_; }
  bool done() const { return index_ >= count_; }

private:
  uint8_t count_ = 0;
  uint8_t index_ = 0;
  uint32_t at_ = 0;
};

/**
 * Triángulo 0 → 255 → 0 cada periodMs (t = ms desde que empezó): el medidor
 * de potencia que sube y baja mientras se sostiene A.
 */
inline uint8_t pingPong(uint32_t t, uint32_t periodMs) {
  if (periodMs < 2) {
    return 0;
  }
  const uint32_t half = periodMs / 2;
  const uint32_t p = t % periodMs;
  const uint64_t level =
      p < half ? static_cast<uint64_t>(p) * 255 / half
               : static_cast<uint64_t>(periodMs - p) * 255 / (periodMs - half);
  return static_cast<uint8_t>(level);
}

} // namespace game
