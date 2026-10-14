/**
 * @file penalty.h
 * @brief Reglas de los penales (F7.2): zonas, potencia, quién gana la tanda
 * y la CPU (tirador y portero que aprende del jugador).
 *
 * Solo cabecera y sin Arduino, como games/engine.h: la app (apps/penalty) es
 * la pantalla y los botones; esto es todo lo que decide. La prueba en la PC
 * (tools/test_game_engine.py) compila este header, y los penales por IR
 * (F7.3) usarán las mismas reglas.
 *
 * Portería vista desde el tirador: 3 columnas (izquierda, centro, derecha) ×
 * 2 filas (arriba, abajo); zona = fila * COLUMNS + columna. El portero se
 * lanza a una columna (centro = se queda).
 *
 * Umbrales y pesos ajustados con jugadores simulados (F7.7, PenaltyTest en
 * tools/test_game_engine.py): sin entender el medidor se gana ~28 %, con el
 * medidor ~50 % y variando la columna y leyendo al tirador ~78 %. El playtest
 * con personas puede moverlos; la prueba avisa si salen de esas bandas.
 */
#pragma once

#include <stdint.h>

#include "engine.h"

namespace penalty {

constexpr uint8_t COLUMNS = 3;
constexpr uint8_t ROWS = 2;
constexpr uint8_t ZONES = COLUMNS * ROWS;
constexpr uint8_t CENTER = 1;
constexpr uint8_t KICKS = 5; // Por lado; luego muerte súbita

// Potencia del medidor (0-255).
constexpr uint8_t WEAK =
    70; // Debajo: el portero llega desde la columna de al lado
constexpr uint8_t CORNER = 200; // Arriba en una esquina y desde aquí: imparable
constexpr uint8_t OVER = 230;   // Arriba de esto: afuera

// Portero de la CPU: peso de cada columna = BASE + veces que el jugador tiró
// ahí (se guarda entre partidas). Con BASE alto adivina menos.
constexpr uint8_t LEARN_BASE = 2;
constexpr uint8_t LEARN_MAX = 30; // Al llegar, todo a la mitad: olvida lo viejo
// Tirador de la CPU: una columna favorita por partida que el jugador puede
// descubrir; el resto al azar. Nunca tira débil.
constexpr uint8_t FAVORITE_PERCENT = 50;
constexpr uint8_t CPU_MIN_POWER = 90;
constexpr uint8_t CPU_POWER_SPAN = 150; // 90..239: ~6 % afuera

// Guante de Oro (specials::Id::GoldenGlove): atajadas en una tanda. Una tanda
// perfecta (3 goles y 3 atajadas) termina tras el 3er tiro de la CPU, así que
// con más de 3 jugar perfecto no lo daría (F7.7; la prueba en la PC lo exige).
constexpr uint8_t GOLDEN_GLOVE_SAVES = 3;

inline uint8_t column(uint8_t zone) { return zone % COLUMNS; }
inline uint8_t row(uint8_t zone) { return zone / COLUMNS; }

enum class Result : uint8_t { Goal, Saved, Out };

struct Shot {
  uint8_t zone;
  uint8_t power;
};

/** Qué pasa con el tiro si el portero se lanza a la columna `dive`. */
inline Result resolve(Shot shot, uint8_t dive) {
  if (shot.power > OVER) {
    return Result::Out;
  }
  const uint8_t col = column(shot.zone);
  if (col == dive) {
    const bool corner = row(shot.zone) == 0 && col != CENTER;
    return corner && shot.power >= CORNER ? Result::Goal : Result::Saved;
  }
  const uint8_t gap = col > dive ? col - dive : dive - col;
  return shot.power < WEAK && gap == 1 ? Result::Saved : Result::Goal;
}

/**
 * Zona donde se dibuja al portero al final del tiro: si atajó, la del balón
 * (también si llegó de al lado a un tiro débil); si no, su columna en la otra
 * fila, así nunca se encima con un balón que entró.
 */
inline uint8_t keeperZone(Shot shot, uint8_t dive, Result result) {
  if (result == Result::Saved) {
    return shot.zone;
  }
  return (ROWS - 1 - row(shot.zone)) * COLUMNS + dive;
}

/** Marcador de la tanda. Lado 0 = jugador (tira primero), 1 = CPU. */
struct Match {
  uint8_t taken[2] = {};
  uint8_t goals[2] = {};
  uint32_t history[2] = {}; // Bit 0 = último tiro (1 = gol)
  uint8_t saves = 0;        // Atajadas del jugador

  uint8_t shooter() const { return taken[0] > taken[1] ? 1 : 0; }

  void record(Result result) {
    const uint8_t side = shooter();
    const bool goal = result == Result::Goal;
    ++taken[side];
    goals[side] += goal;
    history[side] = history[side] << 1 | goal;
    saves += side == 1 && result == Result::Saved;
  }

  /**
   * Terminó: alguien ya no alcanza al otro con los tiros que le quedan (5 por
   * lado, o la ronda de muerte súbita en curso).
   */
  bool over() const {
    const uint8_t round = taken[0] > KICKS || taken[1] > KICKS
                              ? (taken[0] > taken[1] ? taken[0] : taken[1])
                              : KICKS;
    const int left0 = round - taken[0];
    const int left1 = round - taken[1];
    return goals[0] + left0 < goals[1] || goals[1] + left1 < goals[0];
  }

  bool playerWon() const { return over() && goals[0] > goals[1]; }
};

/**
 * La CPU. Portero y tirador usan secuencias distintas del RNG (stream 1 y 2):
 * los tiros de la CPU dependen solo de la semilla, no de lo que haga el
 * jugador.
 */
class Cpu {
public:
  /** Columnas a las que ha tirado el jugador (games.bin las conserva). */
  uint8_t seen[COLUMNS] = {};

  void start(uint64_t seed) {
    keeper_.seed(seed, 1);
    shooter_.seed(seed, 2);
    favorite_ = shooter_.below(COLUMNS);
  }

  /** El portero elige antes de ver el tiro; luego learn() con el tiro. */
  uint8_t dive() {
    uint32_t total = 0;
    for (uint8_t c = 0; c < COLUMNS; ++c) {
      total += LEARN_BASE + seen[c];
    }
    uint32_t pick = keeper_.below(total);
    for (uint8_t c = 0; c < COLUMNS; ++c) {
      const uint32_t weight = LEARN_BASE + seen[c];
      if (pick < weight) {
        return c;
      }
      pick -= weight;
    }
    return CENTER;
  }

  void learn(uint8_t col) {
    if (col >= COLUMNS) {
      return;
    }
    if (++seen[col] >= LEARN_MAX) {
      for (uint8_t &s : seen) {
        s /= 2;
      }
    }
  }

  Shot shoot() {
    const bool favorite = shooter_.chance(FAVORITE_PERCENT);
    const uint8_t col = favorite ? favorite_ : shooter_.below(COLUMNS);
    const uint8_t r = shooter_.below(ROWS);
    const uint8_t power = CPU_MIN_POWER + shooter_.below(CPU_POWER_SPAN);
    return {static_cast<uint8_t>(r * COLUMNS + col), power};
  }

private:
  game::Rng keeper_;
  game::Rng shooter_;
  uint8_t favorite_ = CENTER;
};

} // namespace penalty
