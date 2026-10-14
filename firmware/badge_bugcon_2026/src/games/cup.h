/**
 * @file cup.h
 * @brief Reglas de la Copa BugCon (F7.4): plantillas de 5 estampas, tácticas,
 * la simulación de cada jugada y las estadísticas del partido.
 *
 * Solo cabecera y sin Arduino, como games/penalty.h: la app (apps/cup) arma
 * las plantillas desde el álbum y dibuja; esto es todo lo que decide. La
 * prueba en la PC (tools/test_game_engine.py) compila este header.
 *
 * Partido: 2 tiempos × HALF_PLAYS jugadas. En cada jugada los dos lados eligen
 * una táctica y play() decide, con las estadísticas de las plantillas:
 *  1. Quién tiene el balón: control (HAX) de cada lado.
 *  2. Con Parche, el lado con el balón solo lo guarda (no ataca).
 *  3. Si el ataque (ATK) pasa a la defensa (DEF; con Parche, también HAX).
 *  4. Si el tirador le gana al portero (SUERTE ayuda a los dos).
 * La táctica que le gana a la del otro (BEATS) suma EDGE_PERCENT a su control
 * y a su ataque: Atacar > Parche > Presionar > Contragolpe > Atacar.
 *
 * Determinista: la jugada n usa Rng(semilla, STREAM_PLAY + n) y la CPU
 * Rng(semilla, STREAM_CPU + n). Misma semilla, plantillas y tácticas = mismo
 * partido en cualquier badge y en la PC (base de F7.5, Copa por IR).
 *
 * Pesos y umbrales ajustados con jugadores simulados (F7.7, CupTest en
 * tools/test_game_engine.py): con la plantilla sin editar y tácticas al azar
 * se pierde < 50 %, leer a la CPU sube ~10 puntos y la plantilla completa
 * gana ~80 %. El playtest con personas puede moverlos.
 */
#pragma once

#include <stdint.h>

#include "engine.h"

namespace cup {

constexpr uint8_t SQUAD = 5;
constexpr uint8_t HALF_PLAYS = 6;
constexpr uint8_t PLAYS = 2 * HALF_PLAYS;

// Estadísticas de la estampa (card::Stat), en ese orden.
enum Stat : uint8_t { ATK, DEF, HAX, LUCK, STAT_COUNT };
// Posiciones del catálogo (card::positionName), en ese orden. Cualquier otro
// valor (card::NONE) = sin posición: pesa 100 % en todo.
enum Position : uint8_t {
  KEEPER,
  DEFENDER,
  MIDFIELDER,
  FORWARD,
  PENTESTER,
  POSITION_COUNT
};
enum Tactic : uint8_t { ATTACK, PRESS, COUNTER, PATCH, TACTIC_COUNT };

// Una estadística en 0 todavía juega: la estampa sin editar = un suplente.
constexpr uint8_t STAT_FLOOR = 50;
// Peso (%) de ATK, DEF y HAX en la fuerza del equipo según la posición.
constexpr uint8_t WEIGHT[POSITION_COUNT][3] = {
    {0, 150, 50},    // Portero
    {50, 150, 50},   // Defensa
    {100, 100, 150}, // Medio
    {150, 50, 50},   // Delantero
    {100, 50, 150},  // Pentester
};
// La táctica que le gana a la otra: + este % a su control y a su ataque.
constexpr uint8_t EDGE_PERCENT = 40;
// Ataque (%) de cada táctica con el balón (Parche no ataca) y defensa (%) sin
// él; Parche suma además PATCH_HAX % del HAX del equipo.
constexpr uint8_t TACTIC_ATTACK[TACTIC_COUNT] = {130, 100, 100, 0};
constexpr uint8_t TACTIC_DEFENSE[TACTIC_COUNT] = {70, 100, 120, 110};
constexpr uint8_t PATCH_HAX = 50;
// Sin Portero en la plantilla ataja el de más DEF, a este %.
constexpr uint8_t NO_KEEPER_PERCENT = 50;
// Tiro contra portero: el tirador pesa este % (sube = más goles).
constexpr uint8_t SHOT_PERCENT = 140;
// CPU: con este % elige la táctica que le gana a la que más usa el jugador
// (alto = se le puede leer; repetir táctica se castiga más).
constexpr uint8_t ADAPT_PERCENT = 60;
// Plantilla de la CPU: cada estadística 0..RIVAL_SPREAD-1 y la principal de
// su posición + RIVAL_MAIN (la estampa del asistente admite hasta 200 en
// total, cfg::card::STAT_BUDGET). Cerca de una estampa sin editar, que es lo
// normal en el evento: así la primera Copa no se pierde casi siempre.
constexpr uint8_t RIVAL_SPREAD = 8;
constexpr uint8_t RIVAL_MAIN = 8;

constexpr uint64_t STREAM_PLAY = 16;
constexpr uint64_t STREAM_CPU = STREAM_PLAY + PLAYS;
constexpr uint64_t STREAM_RIVAL = STREAM_CPU + PLAYS;

/** La táctica que `t` vence. */
inline Tactic beats(Tactic t) {
  static constexpr Tactic BEATS[TACTIC_COUNT] = {PATCH, COUNTER, ATTACK, PRESS};
  return BEATS[t % TACTIC_COUNT];
}
/** La táctica que vence a `t`. */
inline Tactic answer(Tactic t) {
  for (uint8_t u = 0; u < TACTIC_COUNT; ++u) {
    if (beats(static_cast<Tactic>(u)) == t) {
      return static_cast<Tactic>(u);
    }
  }
  return ATTACK;
}
/** +1 si `t` le gana a `u`, -1 si pierde, 0 si ninguna. */
inline int edge(Tactic t, Tactic u) {
  return beats(t) == u ? 1 : beats(u) == t ? -1 : 0;
}

struct Player {
  uint8_t stats[STAT_COUNT]; // 0..99 (cfg::card::STAT_MAX)
  uint8_t position;          // Position o card::NONE
};
struct Squad {
  Player players[SQUAD];
};

/** Valor de una estadística en el partido (con STAT_FLOOR). */
inline uint32_t value(const Player &p, Stat stat) {
  return STAT_FLOOR + p.stats[stat];
}

/** Valor ponderado por la posición (ATK, DEF o HAX). */
inline uint32_t weighted(const Player &p, Stat stat) {
  const uint32_t w = p.position < POSITION_COUNT && stat < LUCK
                         ? WEIGHT[p.position][stat]
                         : 100;
  return value(p, stat) * w / 100;
}

/** Fuerza del equipo en ATK, DEF o HAX; SUERTE es el promedio. */
inline uint32_t strength(const Squad &s, Stat stat) {
  uint32_t total = 0;
  for (const Player &p : s.players) {
    total += stat == LUCK ? value(p, LUCK) : weighted(p, stat);
  }
  return stat == LUCK ? total / SQUAD : total;
}

/** Quién ataja: el Portero de más DEF; sin Portero, el de más DEF. */
inline uint8_t keeper(const Squad &s) {
  uint8_t best = 0;
  bool found = false;
  for (uint8_t i = 0; i < SQUAD; ++i) {
    const bool isKeeper = s.players[i].position == KEEPER;
    if ((isKeeper && !found) ||
        (isKeeper == found &&
         s.players[i].stats[DEF] > s.players[best].stats[DEF])) {
      best = i;
      found = found || isKeeper;
    }
  }
  return best;
}

/** Atajada del portero: DEF (a la mitad si no es Portero). */
inline uint32_t keeperValue(const Squad &s) {
  const Player &k = s.players[keeper(s)];
  return k.position == KEEPER ? value(k, DEF)
                              : value(k, DEF) * NO_KEEPER_PERCENT / 100;
}

/** Un jugador al azar con peso = su valor ponderado en `stat`. */
inline uint8_t pick(game::Rng &rng, const Squad &s, Stat stat) {
  uint32_t total = 0;
  for (const Player &p : s.players) {
    total += weighted(p, stat) + 1;
  }
  uint32_t r = rng.below(total);
  for (uint8_t i = 0; i < SQUAD; ++i) {
    const uint32_t w = weighted(s.players[i], stat) + 1;
    if (r < w) {
      return i;
    }
    r -= w;
  }
  return 0;
}

/** Plantilla de la CPU: Portero, Defensa, Medio, Delantero y Pentester. */
inline Squad rivalSquad(uint64_t seed) {
  static constexpr Stat MAIN[POSITION_COUNT] = {DEF, DEF, HAX, ATK, HAX};
  game::Rng rng(seed, STREAM_RIVAL);
  Squad s = {};
  for (uint8_t i = 0; i < SQUAD; ++i) {
    Player &p = s.players[i];
    p.position = i;
    for (uint8_t &stat : p.stats) {
      stat = rng.below(RIVAL_SPREAD);
    }
    p.stats[MAIN[i]] += RIVAL_MAIN;
  }
  return s;
}

enum class Outcome : uint8_t {
  Goal,    // `actor` (lado ball) mete gol
  Saved,   // `actor` tira y `rival` (el portero del otro lado) ataja
  Blocked, // `rival` (defensa del otro lado) corta el ataque de `actor`
  Quiet,   // Parche con el balón: `actor` lo guarda, no hay ataque
};

/** Una jugada: jugadores como índices de la plantilla de su lado. */
struct Play {
  uint8_t number; // 0..PLAYS-1
  uint8_t ball;   // Lado con el balón: 0 = yo, 1 = el rival
  Outcome outcome;
  uint8_t actor; // Del lado ball
  uint8_t rival; // Del otro lado
  Tactic tactic[2];
};

struct Stats {
  uint8_t goals[2];
  uint8_t shots[2];  // Tiros a portería
  uint8_t saves[2];  // Atajadas del portero de cada lado
  uint8_t blocks[2]; // Ataques cortados por cada lado
  uint8_t ball[2];   // Jugadas con el balón (posesión)
  uint8_t scored[2][SQUAD];
};

/** El partido. Lado 0 = yo, 1 = el rival (la CPU o, con F7.5, otro badge). */
class Match {
public:
  Squad squad[2] = {};
  Stats stats = {};
  uint8_t played = 0;

  void start(const Squad &mine, const Squad &rival, uint64_t seed) {
    squad[0] = mine;
    squad[1] = rival;
    stats = {};
    played = 0;
    seed_ = seed;
    for (uint8_t &u : used_) {
      u = 0;
    }
  }

  uint64_t seed() const { return seed_; }
  bool over() const { return played >= PLAYS; }
  /** Tiempo de la próxima jugada: 0 o 1. */
  uint8_t half() const { return played < HALF_PLAYS ? 0 : 1; }
  /** Minuto en que termina la jugada n (de 1 a 90). */
  static uint8_t minute(uint8_t n) { return (n + 1) * 90 / PLAYS; }
  /** 0 = gané, 1 = ganó el rival, -1 = empate. */
  int winner() const {
    return stats.goals[0] > stats.goals[1]   ? 0
           : stats.goals[1] > stats.goals[0] ? 1
                                             : -1;
  }

  /**
   * Táctica de la CPU para la próxima jugada: a veces la que le gana a la que
   * más ha usado el jugador; si no, al azar.
   */
  Tactic cpuTactic() const {
    game::Rng rng(seed_, STREAM_CPU + played);
    if (played > 0 && rng.chance(ADAPT_PERCENT)) {
      uint8_t top = 0;
      for (uint8_t t = 1; t < TACTIC_COUNT; ++t) {
        top = used_[t] > used_[top] ? t : top;
      }
      return answer(static_cast<Tactic>(top));
    }
    return static_cast<Tactic>(rng.below(TACTIC_COUNT));
  }

  /** Juega la próxima jugada. Con el partido terminado no hace nada. */
  Play play(Tactic mine, Tactic rival) {
    Play p = {};
    p.number = played;
    p.tactic[0] = static_cast<Tactic>(mine % TACTIC_COUNT);
    p.tactic[1] = static_cast<Tactic>(rival % TACTIC_COUNT);
    if (over()) {
      p.outcome = Outcome::Quiet;
      return p;
    }
    game::Rng rng(seed_, STREAM_PLAY + played);
    uint32_t control[2];
    for (uint8_t s = 0; s < 2; ++s) {
      control[s] = boost(strength(squad[s], HAX), p.tactic[s], p.tactic[1 - s]);
    }
    const uint8_t a = rng.below(control[0] + control[1]) < control[0] ? 0 : 1;
    const uint8_t d = 1 - a;
    const Squad &att = squad[a];
    const Squad &def = squad[d];
    p.ball = a;
    ++stats.ball[a];
    ++used_[p.tactic[0]];
    ++played;

    if (p.tactic[a] == PATCH) {
      p.outcome = Outcome::Quiet;
      p.actor = pick(rng, att, HAX);
      return p;
    }
    const uint32_t attack =
        boost(strength(att, ATK) * TACTIC_ATTACK[p.tactic[a]] / 100,
              p.tactic[a], p.tactic[d]);
    uint32_t defense =
        strength(def, DEF) * TACTIC_DEFENSE[p.tactic[d]] / 100 + 1;
    if (p.tactic[d] == PATCH) {
      defense += strength(def, HAX) * PATCH_HAX / 100;
    }
    if (rng.below(attack + defense) >= attack) {
      p.outcome = Outcome::Blocked;
      p.actor = pick(rng, att, ATK);
      p.rival = pick(rng, def, DEF);
      ++stats.blocks[d];
      return p;
    }
    p.actor = pick(rng, att, ATK);
    p.rival = keeper(def);
    ++stats.shots[a];
    const uint32_t shot =
        (value(att.players[p.actor], ATK) + strength(att, LUCK) / 2) *
            SHOT_PERCENT / 100 +
        1;
    const uint32_t save = keeperValue(def) + strength(def, LUCK) / 2;
    if (rng.below(shot + save) < shot) {
      p.outcome = Outcome::Goal;
      ++stats.goals[a];
      ++stats.scored[a][p.actor];
    } else {
      p.outcome = Outcome::Saved;
      ++stats.saves[d];
    }
    return p;
  }

private:
  uint64_t seed_ = 0;
  uint8_t used_[TACTIC_COUNT] = {}; // Tácticas del lado 0 (para la CPU)

  // La táctica que gana suma EDGE_PERCENT; la que pierde lo resta. Nunca 0.
  static uint32_t boost(uint32_t base, Tactic t, Tactic u) {
    return base * (100 + EDGE_PERCENT * edge(t, u)) / 100 + 1;
  }
};

} // namespace cup
