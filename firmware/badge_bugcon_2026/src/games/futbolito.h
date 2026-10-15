/**
 * @file futbolito.h
 * @brief Reglas del futbolito de mesa (F7.9): cancha, barras, balón, la CPU y
 * el marcador, un tick a la vez.
 *
 * Solo cabecera y sin Arduino, como games/penalty.h y games/cup.h: la app
 * (apps/futbolito, F7.11) lee la inclinación y los golpes y dibuja; esto es
 * todo lo que decide. La prueba en la PC (tools/test_game_engine.py) compila
 * este header.
 *
 * Cancha vista desde arriba con el badge acostado: COLUMNS × ROWS. La fila 0
 * es la portería de la CPU y la ROWS-1 la tuya. Cuatro barras intercaladas
 * (ROD): de arriba abajo, portero de la CPU, tus 3 delanteros, los 3 de la
 * CPU y tu portero. Todas las barras de un lado se mueven juntas: shift
 * −MAX_SHIFT…+MAX_SHIFT columnas desde el centro. Cada delantera está justo
 * frente al portero rival: el tiro llega en el tick siguiente, así que ver
 * la pantalla un tick tarde se nota (con una fila libre en medio, quien
 * adivinaba la deriva atajaba todo y quien no, nada; 5 × 9 se probó así).
 *
 * Un tick (step(), un cuadro de la e-paper):
 *  1. Barras: la tuya toma Input::shift; la CPU se acerca una columna al
 *     balón con REACT_PERCENT.
 *  2. Choque: si el balón está en la fila de una barra y un muñeco en su
 *     columna, el dueño patea (Input::kick; la CPU con KICK_PERCENT) y sale
 *     hacia la portería rival con deriva = lado al que está tu barra (signo
 *     de shift; la de la CPU, al azar). Sin patada, si venía hacia su
 *     portería, el muñeco lo frena: se queda un tick parado (dir = 0) y el
 *     siguiente sale pateado o, si nadie patea, en un rebote débil derecho
 *     hacia adelante. El balón propio que va hacia adelante pasa entre los
 *     muñecos.
 *  3. El balón avanza una fila con su deriva (−1/0/+1 columna) y rebota en
 *     las bandas. Llegar a la fila 0 o ROWS-1 es gol; el tick siguiente es el
 *     saque desde el centro, de quien recibió el gol.
 * Termina a GOALS_TO_WIN goles o a MAX_TICKS ticks (puede quedar empate).
 *
 * Determinista: la CPU usa Rng(semilla, STREAM_CPU) y los saques
 * Rng(semilla, STREAM_KICKOFF). Misma semilla y mismas entradas = mismo
 * partido en el badge y en la PC (réplica desde el log en F7.11).
 *
 * Constantes ajustadas con jugadores simulados (FutbolitoTest en
 * tools/test_game_engine.py): sin tocar nada se pierde ≥ 90 %, siguiendo el
 * balón con un tick de retraso se gana 40–60 % y jugando perfecto ≥ 80 %. El
 * playtest (F7.7/F7.12) puede moverlas; la prueba avisa si salen de las
 * bandas.
 */
#pragma once

#include <stdint.h>

#include "engine.h"

namespace futbolito {

constexpr int8_t COLUMNS = 5;
constexpr int8_t ROWS = 7;
constexpr int8_t CENTER_COLUMN = COLUMNS / 2;
constexpr int8_t CENTER_ROW = ROWS / 2;
constexpr int8_t MAX_SHIFT = 2;
constexpr int8_t DOLL_GAP = 2; // Columnas entre muñecos de una barra

enum Side : uint8_t { PLAYER, CPU };

struct Rod {
  int8_t row;
  Side side;
  uint8_t dolls;
};
constexpr uint8_t ROD_COUNT = 4;
constexpr Rod ROD[ROD_COUNT] = {
    {1, CPU, 1},           // Portero de la CPU
    {2, PLAYER, 3},        // Tus delanteros
    {4, CPU, 3},           // Delanteros de la CPU
    {ROWS - 2, PLAYER, 1}, // Tu portero
};
constexpr uint8_t CPU_KEEPER = 0, PLAYER_FORWARDS = 1, CPU_FORWARDS = 2,
                  PLAYER_KEEPER = 3;

constexpr uint8_t GOALS_TO_WIN = 3;
// ≈ 2 min con el tick medido (~0.7 s, un refresco parcial de la e-paper).
constexpr uint16_t MAX_TICKS = 170;
// CPU: con este % se mueve una columna hacia el balón en cada tick (bajo =
// llega tarde a los tiros con deriva) y patea al tenerlo (si no, lo frena y
// casi siempre sale en rebote débil: subir KICK_PERCENT la hace más dura).
constexpr uint8_t REACT_PERCENT = 70;
constexpr uint8_t KICK_PERCENT = 20;

constexpr uint64_t STREAM_CPU = 1;
constexpr uint64_t STREAM_KICKOFF = 2;

inline int8_t sign(int v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

/** Columna del muñeco i (0..dolls-1); puede quedar fuera de la cancha. */
inline int8_t dollColumn(const Rod &rod, int8_t shift, uint8_t i) {
  return CENTER_COLUMN + shift +
         (static_cast<int8_t>(i) - static_cast<int8_t>(rod.dolls / 2)) *
             DOLL_GAP;
}

inline bool covers(const Rod &rod, int8_t shift, int8_t col) {
  for (uint8_t i = 0; i < rod.dolls; ++i) {
    if (dollColumn(rod, shift, i) == col) {
      return true;
    }
  }
  return false;
}

/**
 * El shift más cercano a `from` que pone un muñeco de la barra en `col` (en
 * empate, el de menor shift); `from` si ninguno llega.
 */
inline int8_t reach(const Rod &rod, int8_t col, int8_t from) {
  int8_t best = from;
  int bestGap = 99;
  for (int8_t s = -MAX_SHIFT; s <= MAX_SHIFT; ++s) {
    const int gap = s > from ? s - from : from - s;
    if (covers(rod, s, col) && gap < bestGap) {
      best = s;
      bestGap = gap;
    }
  }
  return best;
}

/**
 * Inclinación → shift de tus barras (F7.11). `tiltMg` = gravedad en el eje de
 * inclinar menos el cero tomado en la mesa, con signo. El nivel k
 * (1..MAX_SHIFT) se alcanza a `deadbandMg` + (k−1)·`stepMg` y, si ya se
 * tenía (`current`), se suelta hasta `hystMg` por debajo: el ruido del
 * sensor en un borde no hace temblar las barras.
 */
inline int8_t tiltShift(int tiltMg, int8_t current, int deadbandMg, int stepMg,
                        int hystMg) {
  const int8_t side = sign(tiltMg);
  const int mag = tiltMg * side;
  const int held = sign(current) == side ? current * side : 0;
  int8_t level = 0;
  for (int8_t k = 1; k <= MAX_SHIFT; ++k) {
    const int on = deadbandMg + (k - 1) * stepMg;
    if (mag >= (k <= held ? on - hystMg : on)) {
      level = k;
    }
  }
  return side * level;
}

/** Barra en la fila `row`, o nullptr. */
inline const Rod *rodAt(int8_t row) {
  for (const Rod &rod : ROD) {
    if (rod.row == row) {
      return &rod;
    }
  }
  return nullptr;
}

/** Hacia dónde patea cada lado: −1 = arriba (la portería de la CPU). */
inline int8_t forward(Side side) { return side == PLAYER ? -1 : 1; }

struct Ball {
  int8_t row;
  int8_t col;
  int8_t dir;   // −1 sube, +1 baja, 0 frenado por un muñeco
  int8_t drift; // −1/0/+1 columna por tick
};

/** Mueve el balón una fila con su deriva y lo rebota en las bandas. */
inline bool roll(Ball &ball) {
  ball.row += ball.dir;
  ball.col += ball.drift;
  if (ball.col < 0 || ball.col >= COLUMNS) {
    ball.col = ball.col < 0 ? -ball.col : 2 * (COLUMNS - 1) - ball.col;
    ball.drift = -ball.drift;
    return true;
  }
  return false;
}

/** Lo que pasó en un tick (bits de Step::events). */
enum Event : uint8_t {
  KICK = 1,    // Patada de `side`
  BLOCK = 2,   // `side` frenó el balón
  WALL = 4,    // Rebote en la banda
  GOAL = 8,    // Gol de `side`
  KICKOFF = 16 // Saque de `side`
};

struct Step {
  uint8_t events;
  Side side;
};

struct Input {
  int8_t shift; // −MAX_SHIFT..MAX_SHIFT (se recorta)
  bool kick;
};

class Match {
public:
  Ball ball = {};
  int8_t shift[2] = {};
  uint8_t goals[2] = {};
  uint16_t ticks = 0;

  void start(uint64_t seed) {
    cpu_.seed(seed, STREAM_CPU);
    kickoff_.seed(seed, STREAM_KICKOFF);
    shift[PLAYER] = shift[CPU] = 0;
    goals[PLAYER] = goals[CPU] = 0;
    ticks = 0;
    kickoff(PLAYER);
  }

  bool over() const {
    return goals[PLAYER] >= GOALS_TO_WIN || goals[CPU] >= GOALS_TO_WIN ||
           ticks >= MAX_TICKS;
  }

  /** 0 = gané, 1 = ganó la CPU, -1 = empate. */
  int winner() const {
    return goals[PLAYER] > goals[CPU] ? 0 : goals[CPU] > goals[PLAYER] ? 1 : -1;
  }

  /**
   * La barra de la CPU que sigue al balón: la que lo va a recibir (el balón
   * frenado sale hacia adelante de quien lo frenó).
   */
  static const Rod &cpuTarget(const Ball &b) {
    const int8_t dir = b.dir != 0 ? b.dir : forward(rodAt(b.row)->side);
    return dir < 0 && b.row < ROD[CPU_FORWARDS].row ? ROD[CPU_KEEPER]
                                                    : ROD[CPU_FORWARDS];
  }

  /** Un tick. Sin efecto si ya terminó. */
  Step step(Input in) {
    Step out = {0, PLAYER};
    if (over()) {
      return out;
    }
    ++ticks;
    if (ball.row == 0 || ball.row == ROWS - 1) {
      kickoff(ball.row == 0 ? CPU : PLAYER); // Saca quien recibió el gol
      out = {KICKOFF, ball.dir < 0 ? PLAYER : CPU};
      return out;
    }

    shift[PLAYER] = in.shift < -MAX_SHIFT  ? -MAX_SHIFT
                    : in.shift > MAX_SHIFT ? MAX_SHIFT
                                           : in.shift;
    const int8_t want = reach(cpuTarget(ball), ball.col, shift[CPU]);
    if (want != shift[CPU] && cpu_.chance(REACT_PERCENT)) {
      shift[CPU] += sign(want - shift[CPU]);
    }

    const Rod *rod = rodAt(ball.row);
    if (rod != nullptr && covers(*rod, shift[rod->side], ball.col)) {
      const Side side = rod->side;
      const bool kick = side == PLAYER ? in.kick : cpu_.chance(KICK_PERCENT);
      if (kick) {
        ball.dir = forward(side);
        ball.drift =
            side == PLAYER
                ? sign(shift[side])
                : static_cast<int8_t>(static_cast<int>(cpu_.below(3)) - 1);
        out = {KICK, side};
      } else if (ball.dir == -forward(side)) {
        ball.dir = 0; // Frenado: un tick para patear
        ball.drift = 0;
        out = {BLOCK, side};
        return out;
      }
    }
    if (ball.dir == 0) {
      // Frenado y nadie pateó: rebote débil, derecho hacia adelante.
      ball.dir = rod != nullptr ? forward(rod->side) : 1;
    }

    if (roll(ball)) {
      out.events |= WALL;
    }
    if (ball.row == 0 || ball.row == ROWS - 1) {
      const Side scorer = ball.row == 0 ? PLAYER : CPU;
      ++goals[scorer];
      out.events |= GOAL;
      out.side = scorer;
    }
    return out;
  }

private:
  void kickoff(Side side) {
    ball = {CENTER_ROW, CENTER_COLUMN, forward(side),
            static_cast<int8_t>(static_cast<int>(kickoff_.below(3)) - 1)};
  }

  game::Rng cpu_;
  game::Rng kickoff_;
};

} // namespace futbolito
