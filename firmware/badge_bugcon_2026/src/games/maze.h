/**
 * @file maze.h
 * @brief Reglas del laberinto: una pelotita que avanza una celda por tick
 * hacia donde se inclina el badge, esquiva paredes y hoyos y llega a la meta.
 *
 * Solo cabecera y sin Arduino, como games/futbolito.h: la app lee la
 * inclinación (o las flechas) y dibuja; esto es todo lo que decide. La prueba
 * en la PC (tools/test_game_engine.py) compila este header.
 *
 * Por qué por celdas: la e-paper da ~1.2 cuadros por segundo. Con física
 * continua la pelotita recorrería varias celdas entre dos cuadros y caería en
 * un hoyo que nadie vio. Aquí un step() es un cuadro, la pelotita se mueve a
 * lo más una celda y solo mientras haya inclinación: lo que se ve en pantalla
 * es exactamente lo que juzgan las reglas.
 *
 * Un nivel es un mapa ASCII de w × h (filas seguidas, sin separadores):
 *   '#' pared, '.' piso, 'O' hoyo, 'S' salida, 'M' meta.
 * El borde va cerrado con paredes y hay una sola S y una sola M (valid()).
 * Caer en un hoyo reinicia desde S; los ticks y las caídas se acumulan.
 *
 * Coordenadas: x = columna (0 a la izquierda), y = fila (0 arriba).
 */
#pragma once

#include <stdint.h>

namespace maze {

constexpr uint8_t MAX_W = 16;
constexpr uint8_t MAX_H = 14;
constexpr uint16_t MAX_CELLS = MAX_W * MAX_H;
constexpr uint8_t UNREACHABLE = 255;

enum Cell : uint8_t { FLOOR, WALL, HOLE, START, FINISH };

/** Hacia dónde va la pelotita; NONE = el badge está derecho. */
enum Dir : uint8_t { NONE, UP, DOWN, LEFT, RIGHT };

struct Level {
  uint8_t w;
  uint8_t h;
  const char *map; // w × h caracteres
};

struct Pos {
  int8_t x;
  int8_t y;
};

inline bool operator==(Pos a, Pos b) { return a.x == b.x && a.y == b.y; }

/** La celda vecina en `dir` (la misma con NONE). */
inline Pos next(Pos p, Dir dir) {
  switch (dir) {
  case UP:
    return {p.x, static_cast<int8_t>(p.y - 1)};
  case DOWN:
    return {p.x, static_cast<int8_t>(p.y + 1)};
  case LEFT:
    return {static_cast<int8_t>(p.x - 1), p.y};
  case RIGHT:
    return {static_cast<int8_t>(p.x + 1), p.y};
  default:
    return p;
  }
}

/** Fuera del mapa cuenta como pared. */
inline Cell cellAt(const Level &level, Pos p) {
  if (p.x < 0 || p.y < 0 || p.x >= level.w || p.y >= level.h) {
    return WALL;
  }
  switch (level.map[p.y * level.w + p.x]) {
  case '.':
    return FLOOR;
  case 'O':
    return HOLE;
  case 'S':
    return START;
  case 'M':
    return FINISH;
  default:
    return WALL;
  }
}

/**
 * El mapa mide w × h, solo trae caracteres conocidos, el borde es pared y hay
 * exactamente una S y una M.
 */
inline bool valid(const Level &level) {
  if (level.map == nullptr || level.w < 3 || level.h < 3 || level.w > MAX_W ||
      level.h > MAX_H) {
    return false;
  }
  const uint16_t size = level.w * level.h;
  uint8_t starts = 0, finishes = 0;
  for (uint16_t i = 0; i < size; ++i) {
    const char c = level.map[i];
    if (c == '\0' ||
        (c != '#' && c != '.' && c != 'O' && c != 'S' && c != 'M')) {
      return false;
    }
    const uint8_t x = i % level.w, y = i / level.w;
    if ((x == 0 || y == 0 || x == level.w - 1 || y == level.h - 1) &&
        c != '#') {
      return false;
    }
    starts += c == 'S';
    finishes += c == 'M';
  }
  return level.map[size] == '\0' && starts == 1 && finishes == 1;
}

/** Posición de la primera celda `cell` ({-1, -1} si no hay). */
inline Pos find(const Level &level, Cell cell) {
  for (int8_t y = 0; y < level.h; ++y) {
    for (int8_t x = 0; x < level.w; ++x) {
      if (cellAt(level, {x, y}) == cell) {
        return {x, y};
      }
    }
  }
  return {-1, -1};
}

/**
 * Pasos mínimos de cada celda a la meta sin pisar hoyos (BFS), en
 * dist[y * w + x]; UNREACHABLE en paredes, hoyos y celdas sin camino.
 * dist en la S es el par del nivel. `dist` mide al menos MAX_CELLS.
 */
inline void distances(const Level &level, uint8_t *dist) {
  const uint16_t size = level.w * level.h;
  for (uint16_t i = 0; i < size; ++i) {
    dist[i] = UNREACHABLE;
  }
  const Pos goal = find(level, FINISH);
  if (goal.x < 0) {
    return;
  }
  uint8_t queue[MAX_CELLS];
  uint16_t head = 0, tail = 0;
  dist[goal.y * level.w + goal.x] = 0;
  queue[tail++] = goal.y * level.w + goal.x;
  while (head < tail) {
    const uint8_t i = queue[head++];
    const Pos p = {static_cast<int8_t>(i % level.w),
                   static_cast<int8_t>(i / level.w)};
    for (uint8_t d = UP; d <= RIGHT; ++d) {
      const Pos n = next(p, static_cast<Dir>(d));
      const Cell c = cellAt(level, n);
      const uint8_t j = n.y * level.w + n.x;
      if (c != WALL && c != HOLE && dist[j] == UNREACHABLE) {
        dist[j] = dist[i] + 1;
        queue[tail++] = j;
      }
    }
  }
}

/** Camino más corto de S a M (UNREACHABLE si no hay). */
inline uint8_t par(const Level &level) {
  uint8_t dist[MAX_CELLS];
  distances(level, dist);
  const Pos s = find(level, START);
  return s.x < 0 ? UNREACHABLE : dist[s.y * level.w + s.x];
}

/**
 * Inclinación → dirección. `dxMg` > 0 = hacia la derecha y `dyMg` > 0 = hacia
 * abajo de la pantalla, ya con el cero restado y el signo de cada eje
 * aplicado. Cuenta el eje que pase `deadbandMg`; la dirección que ya se tenía
 * (`current`) se suelta hasta `hystMg` por debajo, así el ruido en el borde
 * no la hace parpadear. Sin diagonales: si los dos ejes pasan y están a menos
 * de `marginMg` uno del otro, se queda `current` (si es uno de los dos); si
 * no, gana el eje mayor.
 */
inline Dir tiltDir(int dxMg, int dyMg, Dir current, int deadbandMg, int hystMg,
                   int marginMg) {
  const Dir h = dxMg > 0 ? RIGHT : LEFT;
  const Dir v = dyMg > 0 ? DOWN : UP;
  const int ax = dxMg < 0 ? -dxMg : dxMg;
  const int ay = dyMg < 0 ? -dyMg : dyMg;
  const bool hOn = ax >= (current == h ? deadbandMg - hystMg : deadbandMg);
  const bool vOn = ay >= (current == v ? deadbandMg - hystMg : deadbandMg);
  if (hOn && vOn) {
    const int gap = ax > ay ? ax - ay : ay - ax;
    if (gap < marginMg && (current == h || current == v)) {
      return current;
    }
    return ax >= ay ? h : v;
  }
  return hOn ? h : vOn ? v : NONE;
}

/**
 * Estrellas al llegar: 3 en ≤ par ticks y sin caídas, 2 en ≤ 1.5 × par y 1
 * en otro caso.
 */
inline uint8_t stars(uint8_t parTicks, uint16_t ticks, uint8_t falls) {
  if (falls == 0 && ticks <= parTicks) {
    return 3;
  }
  return ticks * 2 <= parTicks * 3 ? 2 : 1;
}

/** Lo que pasó en un tick (bits de Step::events). */
enum Event : uint8_t {
  MOVE = 1, // Avanzó una celda
  BUMP = 2, // Quiso avanzar contra una pared
  FALL = 4, // Cayó en un hoyo y volvió a la S
  GOAL = 8  // Llegó a la meta
};

struct Step {
  uint8_t events;
};

class Run {
public:
  Level level = {};
  Pos ball = {-1, -1};
  Pos start = {-1, -1};
  uint16_t ticks = 0; // Avances (también el que cae en un hoyo)
  uint8_t falls = 0;
  bool done = false;

  /** false si el nivel no es válido (y no hay partida). */
  bool begin(const Level &l) {
    if (!valid(l)) {
      done = true;
      return false;
    }
    level = l;
    start = find(l, START);
    ball = start;
    ticks = 0;
    falls = 0;
    done = false;
    return true;
  }

  Cell cell(Pos p) const { return cellAt(level, p); }

  /** Un tick con la dirección vigente. Sin efecto con NONE o ya en la meta. */
  Step step(Dir dir) {
    Step out = {0};
    if (done || dir == NONE) {
      return out;
    }
    const Pos to = next(ball, dir);
    if (cell(to) == WALL) {
      out.events = BUMP; // Chocar no cuenta como paso
      return out;
    }
    if (ticks < UINT16_MAX) {
      ++ticks;
    }
    switch (cell(to)) {
    case HOLE:
      if (falls < UINT8_MAX) {
        ++falls;
      }
      ball = start;
      out.events = MOVE | FALL;
      break;
    case FINISH:
      ball = to;
      done = true;
      out.events = MOVE | GOAL;
      break;
    default:
      ball = to;
      out.events = MOVE;
      break;
    }
    return out;
  }
};

// Niveles en orden de dificultad. Mundo 1: 8 columnas (celdas de 24 px), sin
// hoyos, una o dos vueltas.
constexpr Level LEVELS[] = {
    {8, 6,
     "########"
     "#S....##"
     "#####.##"
     "#####.##"
     "#####M##"
     "########"},
    {8, 7,
     "########"
     "#S#....#"
     "#.#.##.#"
     "#...#..#"
     "###.#.##"
     "#M....##"
     "########"},
    {8, 7,
     "########"
     "#S.....#"
     "#.####.#"
     "#.#M...#"
     "#.######"
     "#......#"
     "########"},
    // Mundo 2: 10 columnas (celdas de 20 px) y hoyos donde se pasa de largo.
    {10, 8,
     "##########"
     "#S......O#"
     "#######.##"
     "#.O.....##"
     "####.#####"
     "#....O...#"
     "#M########"
     "##########"},
    {10, 8,
     "##########"
     "#S.....O##"
     "######.###"
     "#M.#...O.#"
     "#..#.#####"
     "#.O#.....#"
     "#......#.#"
     "##########"},
    {10, 8,
     "##########"
     "#S#...O..#"
     "#.#.#.##.#"
     "#...#.O#.#"
     "#####....#"
     "#M.####O.#"
     "##.......#"
     "##########"},
    // Mundo 3: 12 columnas (celdas de 16 px), pasillos de una celda con un
    // hoyo al final de casi cada recta y al lado del camino.
    {12, 10,
     "############"
     "#S...#######"
     "####.#O#####"
     "####.....O##"
     "########.###"
     "#####O##.###"
     "###......###"
     "##O.####O###"
     "#M..########"
     "############"},
    {12, 10,
     "############"
     "#S###.....##"
     "#.O##.##O.##"
     "#.#O#.###.##"
     "#.....O##.O#"
     "#########.##"
     "######O##.##"
     "##O.......##"
     "#M..########"
     "############"},
};
constexpr uint8_t LEVEL_COUNT = sizeof(LEVELS) / sizeof(LEVELS[0]);

} // namespace maze
