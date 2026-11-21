#!/usr/bin/env python3
"""
test_game_engine.py — Pruebas en la PC del motor de juego del badge
(firmware/badge_bugcon_2026/src/games/engine.h), de las reglas de los penales
(games/penalty.h) y de la Copa BugCon (games/cup.h): compila los
headers con el
compilador de C++ de la PC, revisa estados, temporizadores (con el desborde
de millis()), el ritmo de los cuadros y el medidor, y compara el RNG con el
vector de pcg32-demo y con pcg32() de aquí. La consola del badge
(`game rng <semilla> <stream> <n>`) da la misma secuencia: así se comprueba
que la semilla da el mismo resultado en el badge y en la PC.
Penales: tabla de resultados, fin de la tanda (5 tiros y muerte súbita), el
portero que aprende y 1000 tandas simuladas.
Copa: ciclo de tácticas, portero, partido determinista, estadísticas
coherentes y balance en 1000 partidos (la plantilla y la táctica pesan).
Laberinto (games/maze.h): mapas válidos, camino más corto, paredes, hoyos y
meta, inclinación → dirección con ruido, estrellas y un jugador simulado
que reacciona tarde.

Uso (biblioteca estándar + un compilador de C++ en el PATH):
  python3 -m unittest tools/test_game_engine.py -v
"""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "firmware/badge_bugcon_2026/src"
CXX = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
MASK64 = (1 << 64) - 1


def pcg32(seed, stream, n):
    """Referencia de game::Rng (pcg32_srandom_r + pcg32_random_r)."""
    state, inc = 0, ((stream << 1) | 1) & MASK64
    out = []

    def step():
        nonlocal state
        old = state
        state = (old * 6364136223846793005 + inc) & MASK64
        xorshifted = (((old >> 18) ^ old) >> 27) & 0xFFFFFFFF
        rot = old >> 59
        return ((xorshifted >> rot) | (xorshifted << ((32 - rot) & 31))) \
            & 0xFFFFFFFF

    step()
    state = (state + seed) & MASK64
    step()
    for _ in range(n):
        out.append(step())
    return out


# Las comprobaciones en C++ imprimen "FAIL <línea>"; las secuencias del RNG,
# "RNG <semilla> <stream> <hex>...".
PROGRAM = r"""
#include <stdio.h>
#include "games/engine.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

enum class Phase { Ready, Meter, Shot };

int main() {
  // Rng: secuencias para comparar con Python; below() en rango y parejo.
  const unsigned long long seeds[][2] = {
      {42, 54}, {0, 0}, {1, 0}, {0xFFFFFFFFull, 7}, {123456789, 1}};
  for (auto &s : seeds) {
    game::Rng rng(s[0], s[1]);
    printf("RNG %llu %llu", s[0], s[1]);
    for (int i = 0; i < 8; ++i) printf(" %08X", (unsigned)rng.next());
    printf("\n");
  }
  game::Rng rng(7, 1);
  int hist[6] = {};
  for (int i = 0; i < 60000; ++i) {
    const uint32_t r = rng.below(6);
    CHECK(r < 6);
    if (r < 6) ++hist[r];
  }
  for (int h : hist) CHECK(h > 9000 && h < 11000);
  CHECK(rng.below(0) == 0);
  CHECK(rng.below(1) == 0);
  int heads = 0;
  for (int i = 0; i < 10000; ++i) heads += rng.chance(30);
  CHECK(heads > 2700 && heads < 3300);
  game::Rng a(99, 3), b(99, 3), c(99, 4);
  bool same = true, differs = false;
  for (int i = 0; i < 100; ++i) {
    const uint32_t x = a.next();
    same = same && x == b.next();
    differs = differs || x != c.next();
  }
  CHECK(same);
  CHECK(differs);

  // State: tiempo en el estado, también al volver a entrar al mismo.
  game::State<Phase> phase;
  CHECK(phase.is(Phase::Ready));
  phase.set(Phase::Meter, 1000);
  CHECK(phase.get() == Phase::Meter && phase.elapsed(1250) == 250);
  phase.set(Phase::Meter, 2000);
  CHECK(phase.elapsed(2000) == 0);

  // Timer: dispara una sola vez, aun cruzando el desborde de millis().
  game::Timer t;
  CHECK(!t.running() && !t.fired(0) && t.progress(0) == 255);
  const uint32_t start = 0xFFFFFF00u;
  t.start(start, 0x200);
  CHECK(t.running() && t.remaining(start + 0x100) == 0x100);
  CHECK(t.progress(start) == 0 && t.progress(start + 0x100) == 127);
  CHECK(!t.fired(start + 0x1FF));
  CHECK(t.fired(start + 0x200));
  CHECK(!t.fired(start + 0x300) && !t.running() && t.remaining(0) == 0);
  t.start(10, 100);
  t.stop();
  CHECK(!t.fired(500));
  t.start(5, 0);
  CHECK(t.fired(5));
  t.start(0, 0xF0000000u);  // Largo: progress() sin desbordar
  CHECK(t.progress(0xE0000000u) == 238);

  // Frames: no avanza sin la pantalla ni antes de frameMs; 3 cuadros.
  game::Frames f;
  f.start(3, 100);
  CHECK(f.index() == 0 && !f.done());
  CHECK(!f.advance(399, true, 300));   // Antes de tiempo
  CHECK(!f.advance(500, false, 300));  // La pantalla sigue ocupada
  CHECK(f.advance(500, true, 300) && f.index() == 1);
  CHECK(!f.advance(700, true, 300));   // Cuenta desde el cuadro anterior
  CHECK(f.advance(800, true, 300) && f.index() == 2 && !f.done());
  CHECK(!f.advance(1100, true, 300) && f.done() && f.index() == 2);
  CHECK(!f.advance(5000, true, 300) && f.index() == 2);
  f.start(1, 0);
  CHECK(!f.advance(300, true, 300) && f.done());

  // pingPong: sube, llega a 255 a la mitad y regresa a 0.
  CHECK(game::pingPong(0, 1200) == 0);
  CHECK(game::pingPong(300, 1200) == 127);
  CHECK(game::pingPong(600, 1200) == 255);
  CHECK(game::pingPong(900, 1200) == 127);
  CHECK(game::pingPong(1200, 1200) == 0);
  CHECK(game::pingPong(1801, 1201) == 255);
  CHECK(game::pingPong(5, 0) == 0 && game::pingPong(5, 1) == 0);
  for (uint32_t ms = 0; ms < 1200; ++ms) {
    const int d = game::pingPong(ms + 1, 1200) - game::pingPong(ms, 1200);
    CHECK(d >= -1 && d <= 1);  // Sin saltos: el medidor sube parejo
  }
  return failures == 0 ? 0 : 1;
}
"""


PENALTY = r"""
#include <stdio.h>
#include <string.h>
#include "games/penalty.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

using penalty::Result;
using penalty::resolve;

// Jugadores simulados. spreadMs = error al soltar A (0 = suelta al
// azar, no entendió el medidor); apunta a 150 o, arriba en una esquina, a
// la escuadra. smart = tira a la columna que menos le ha visto el portero y
// se lanza a la que más ha usado el tirador de la CPU.
struct Profile { int spreadMs; bool smart; };
struct Outcome { int won, glove, kicks, longest; };
static Outcome playtest(Profile p, int n) {
  game::Rng r(77);
  Outcome o = {0, 0, 0, 0};
  uint8_t seen[penalty::COLUMNS] = {};
  for (int i = 0; i < n; ++i) {
    penalty::Match m;
    penalty::Cpu c;
    memcpy(c.seen, seen, sizeof(seen));  // Aprende entre partidas
    c.start(i * 2654435761u);
    int cpuCols[penalty::COLUMNS] = {}, kicks = 0;
    while (!m.over()) {
      ++kicks;
      if (m.shooter() == 0) {
        uint8_t col = r.below(3);
        if (p.smart && !r.chance(30))
          for (uint8_t k = 0; k < 3; ++k) col = c.seen[k] < c.seen[col] ? k : col;
        const uint8_t zone = r.below(2) * 3 + col;
        const bool corner = penalty::row(zone) == 0 && col != penalty::CENTER;
        const int target = (corner ? 215 : 150) * 600 / 255;
        const int s = p.spreadMs;
        int ms = s == 0 ? r.below(1200)
                        : target + (int)(r.below(s + 1) + r.below(s + 1) +
                                         r.below(s + 1)) - 3 * s / 2;
        const uint8_t power = game::pingPong(ms < 0 ? -ms : ms, 1200);
        const uint8_t d = c.dive();
        c.learn(col);
        m.record(resolve({zone, power}, d));
      } else {
        const penalty::Shot s = c.shoot();
        uint8_t d = r.below(3);
        if (p.smart && m.taken[1] > 0)
          for (uint8_t k = 0; k < 3; ++k) d = cpuCols[k] > cpuCols[d] ? k : d;
        ++cpuCols[penalty::column(s.zone)];
        m.record(resolve(s, d));
      }
    }
    memcpy(seen, c.seen, sizeof(seen));
    o.won += m.playerWon();
    o.glove += m.saves >= penalty::GOLDEN_GLOVE_SAVES;
    o.kicks += kicks;
    o.longest = kicks > o.longest ? kicks : o.longest;
  }
  return o;
}

int main() {
  // Zonas: 0-2 arriba (izq, centro, der), 3-5 abajo.
  CHECK(resolve({0, 231}, 2) == Result::Out);      // Demasiado fuerte
  CHECK(resolve({4, 255}, 1) == Result::Out);
  CHECK(resolve({0, 150}, 0) == Result::Saved);    // Misma columna
  CHECK(resolve({3, 220}, 0) == Result::Saved);    // Abajo: sin escuadra
  CHECK(resolve({0, 200}, 0) == Result::Goal);     // A la escuadra
  CHECK(resolve({2, 230}, 2) == Result::Goal);
  CHECK(resolve({0, 199}, 0) == Result::Saved);
  CHECK(resolve({1, 220}, 1) == Result::Saved);    // Arriba al centro
  CHECK(resolve({0, 150}, 2) == Result::Goal);     // Otra columna
  CHECK(resolve({4, 150}, 0) == Result::Goal);
  CHECK(resolve({3, 69}, 1) == Result::Saved);     // Débil: llega de al lado
  CHECK(resolve({4, 69}, 2) == Result::Saved);
  CHECK(resolve({3, 69}, 2) == Result::Goal);      // Débil, lado contrario
  CHECK(resolve({3, 70}, 1) == Result::Goal);

  // El dibujo: el portero termina sobre el balón si y solo si atajó.
  for (uint8_t z = 0; z < penalty::ZONES; ++z)
    for (int p = 0; p < 256; p += 5)
      for (uint8_t d = 0; d < penalty::COLUMNS; ++d) {
        const penalty::Shot s = {z, (uint8_t)p};
        const Result r = resolve(s, d);
        CHECK((penalty::keeperZone(s, d, r) == z) == (r == Result::Saved));
      }

  // Fin de la tanda.
  penalty::Match m;
  CHECK(m.shooter() == 0 && !m.over());
  for (int i = 0; i < 3; ++i) {      // Jugador 3/3, CPU 0/2
    m.record(Result::Goal);
    if (i < 2) m.record(Result::Saved);
  }
  CHECK(m.shooter() == 1 && !m.over() && m.saves == 2);  // La CPU aún empata
  m.record(Result::Out);             // 3-0 con 3 y 3: a la CPU le quedan 2
  CHECK(m.over() && m.playerWon() && m.saves == 2);

  penalty::Match tie;                // 5-5 → muerte súbita
  for (int i = 0; i < 10; ++i) tie.record(Result::Goal);
  CHECK(!tie.over() && tie.shooter() == 0);
  tie.record(Result::Goal);          // Jugador mete: falta la CPU
  CHECK(!tie.over() && tie.shooter() == 1);
  tie.record(Result::Goal);
  CHECK(!tie.over());
  tie.record(Result::Saved);         // Jugador falla
  CHECK(!tie.over());
  tie.record(Result::Goal);          // CPU mete: pierde el jugador
  CHECK(tie.over() && !tie.playerWon() && tie.goals[1] == 7);
  CHECK((tie.history[0] & 0x3) == 0x2 && (tie.history[1] & 0x3) == 0x3);

  penalty::Match early;              // El jugador ya no alcanza
  for (int i = 0; i < 4; ++i) {
    early.record(Result::Saved);
    early.record(Result::Goal);
  }
  CHECK(early.over());               // 0-4 tras 4 y 4: le queda 1, pierde
  CHECK(!early.playerWon());

  // Portero: sin historia, parejo; si el jugador siempre tira a la
  // izquierda, se lanza ahí mucho más.
  penalty::Cpu cpu;
  cpu.start(1234);
  int fresh[3] = {};
  for (int i = 0; i < 3000; ++i) ++fresh[cpu.dive()];
  for (int f : fresh) CHECK(f > 850 && f < 1150);
  for (int i = 0; i < 20; ++i) cpu.learn(0);
  int left = 0;
  for (int i = 0; i < 1000; ++i) left += cpu.dive() == 0;
  CHECK(left > 750);
  for (int i = 0; i < 40; ++i) cpu.learn(2);  // Olvida a la mitad
  CHECK(cpu.seen[2] < penalty::LEARN_MAX && cpu.seen[0] < 20);
  cpu.learn(7);                                // Columna inválida: nada

  // Tirador: misma semilla, mismos tiros, aunque el portero juegue en medio
  // (secuencias separadas); columna favorita >= 50 %; nunca débil.
  penalty::Cpu a, b;
  a.start(99);
  b.start(99);
  int cols[3] = {};
  bool same = true;
  for (int i = 0; i < 2000; ++i) {
    b.dive();
    const penalty::Shot x = a.shoot(), y = b.shoot();
    same = same && x.zone == y.zone && x.power == y.power;
    CHECK(x.zone < penalty::ZONES && x.power >= penalty::CPU_MIN_POWER);
    ++cols[penalty::column(x.zone)];
  }
  CHECK(same);
  int top = 0;
  for (int c : cols) top = c > top ? c : top;
  CHECK(top > 1100);

  // 1000 tandas con jugadas al azar: todas terminan, alternan y el ganador
  // tiene más goles.
  game::Rng play(7);
  for (int n = 0; n < 1000; ++n) {
    penalty::Match t;
    penalty::Cpu c;
    c.start(n);
    int kicks = 0;
    while (!t.over() && kicks < 200) {
      if (t.shooter() == 0) {
        const penalty::Shot s = {(uint8_t)play.below(6),
                                 (uint8_t)play.below(256)};
        const uint8_t d = c.dive();
        c.learn(penalty::column(s.zone));
        t.record(resolve(s, d));
      } else {
        t.record(resolve(c.shoot(), play.below(3)));
      }
      ++kicks;
      const int diff = t.taken[0] - t.taken[1];
      CHECK(diff == 0 || diff == 1);
    }
    CHECK(t.over() && kicks < 200 && t.taken[1] >= 3);
    CHECK(t.playerWon() == (t.goals[0] > t.goals[1]));
    CHECK(t.goals[0] != t.goals[1]);
  }

  // Guante de Oro: la tanda perfecta (3 goles y 3 atajadas) termina 3-0 tras
  // el 3er tiro de la CPU y tiene que darlo.
  penalty::Match perfect;
  while (!perfect.over())
    perfect.record(perfect.shooter() == 0 ? Result::Goal : Result::Saved);
  CHECK(perfect.taken[1] == 3 && perfect.saves >= penalty::GOLDEN_GLOVE_SAVES);

  // Dificultad con jugadores simulados (x1000 de 4000 tandas).
  const int N = 4000;
  const Outcome novice = playtest({0, false}, N);   // No entiende el medidor
  const Outcome casual = playtest({120, false}, N); // Medidor, todo al azar
  const Outcome expert = playtest({70, true}, N);   // Medidor y lee a la CPU
  printf("PLAYTEST ganadas %d/%d/%d guante %d/%d/%d tiros %d/%d/%d max %d\n",
         novice.won * 1000 / N, casual.won * 1000 / N, expert.won * 1000 / N,
         novice.glove * 1000 / N, casual.glove * 1000 / N,
         expert.glove * 1000 / N, novice.kicks * 10 / N, casual.kicks * 10 / N,
         expert.kicks * 10 / N, expert.longest);
  CHECK(novice.won * 1000 / N > 150 && novice.won * 1000 / N < 400);
  CHECK(casual.won * 1000 / N > 400 && casual.won * 1000 / N < 650);
  CHECK(expert.won * 1000 / N > 650 && expert.won * 1000 / N < 950);
  // El guante se gana jugando bien, no perdiendo tiros para alargar la tanda.
  CHECK(expert.glove > novice.glove && expert.glove > casual.glove);
  CHECK(expert.glove * 1000 / N > 150);
  // ~10 tiros por tanda (con ~7 s por tiro, ~70 s): lejos de los 3 min.
  CHECK(casual.kicks * 10 / N < 120);
  return failures == 0 ? 0 : 1;
}
"""


CUP = r"""
#include <stdio.h>
#include "games/cup.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

using namespace cup;

static Squad flat(uint8_t v) {
  Squad s = {};
  for (uint8_t i = 0; i < SQUAD; ++i) {
    for (uint8_t &x : s.players[i].stats) x = v;
    s.players[i].position = i;
  }
  return s;
}

// Fracción de partidos ganados por `me` (x1000) contra la CPU, con la
// táctica fija `fixed` (TACTIC_COUNT = al azar, READS = lee a la CPU) o la
// de `rival` fija.
constexpr int READS = TACTIC_COUNT + 1;
struct Tally { int won, lost, goals; };
static Tally series(const Squad &me, int fixed, int rivalFixed) {
  Tally t = {0, 0, 0};
  game::Rng pick(5);
  for (int n = 0; n < 1000; ++n) {
    Match m;
    m.start(me, rivalSquad(n), n);
    int used[TACTIC_COUNT] = {};
    while (!m.over()) {
      Tactic mine = fixed < TACTIC_COUNT ? (Tactic)fixed
                                         : (Tactic)pick.below(4);
      // Lee a la CPU: le gana a la que la CPU usa contra mi táctica de más.
      if (fixed == READS && m.played > 0 && pick.chance(60)) {
        int top = 0;
        for (int u = 1; u < TACTIC_COUNT; ++u) top = used[u] > used[top] ? u : top;
        mine = answer(answer((Tactic)top));
      }
      ++used[mine];
      const Tactic cpu = rivalFixed < TACTIC_COUNT ? (Tactic)rivalFixed
                                                   : m.cpuTactic();
      m.play(mine, cpu);
    }
    t.won += m.winner() == 0;
    t.lost += m.winner() == 1;
    t.goals += m.stats.goals[0] + m.stats.goals[1];
  }
  return t;
}

int main() {
  // Ciclo: cada táctica le gana a una y pierde con otra.
  for (int t = 0; t < TACTIC_COUNT; ++t) {
    const Tactic a = (Tactic)t;
    CHECK(beats(a) != a && beats(answer(a)) == a && answer(beats(a)) == a);
    int wins = 0, losses = 0;
    for (int u = 0; u < TACTIC_COUNT; ++u) {
      CHECK(edge(a, (Tactic)u) == -edge((Tactic)u, a));
      wins += edge(a, (Tactic)u) == 1;
      losses += edge(a, (Tactic)u) == -1;
    }
    CHECK(wins == 1 && losses == 1);
  }
  CHECK(beats(ATTACK) == PATCH && beats(PATCH) == PRESS &&
        beats(PRESS) == COUNTER && beats(COUNTER) == ATTACK);

  // Portero: el Portero de más DEF; sin Portero, el de más DEF a la mitad.
  Squad s = flat(10);
  s.players[0].position = DEFENDER;
  s.players[3].stats[DEF] = 90;
  s.players[2].position = KEEPER;
  s.players[4].position = KEEPER;
  s.players[4].stats[DEF] = 40;
  CHECK(keeper(s) == 4 && keeperValue(s) == STAT_FLOOR + 40u);
  s.players[2].position = s.players[4].position = MIDFIELDER;
  CHECK(keeper(s) == 3);
  CHECK(keeperValue(s) == (STAT_FLOOR + 90u) * NO_KEEPER_PERCENT / 100);
  CHECK(Match::minute(0) == 7 && Match::minute(5) == 45 &&
        Match::minute(PLAYS - 1) == 90);

  // Determinista: misma semilla, plantillas y tácticas, mismo partido.
  game::Rng t1(9);
  for (int n = 0; n < 200; ++n) {
    Match a, b;
    a.start(flat(n % 99), rivalSquad(n), n * 7919u);
    b.start(flat(n % 99), rivalSquad(n), n * 7919u);
    while (!a.over()) {
      const Tactic mine = (Tactic)t1.below(4);
      const Tactic ca = a.cpuTactic(), cb = b.cpuTactic();
      CHECK(ca == cb);
      const Play x = a.play(mine, ca), y = b.play(mine, cb);
      CHECK(x.ball == y.ball && x.outcome == y.outcome && x.actor == y.actor &&
            x.rival == y.rival && x.number == y.number);
      CHECK(x.actor < SQUAD && x.rival < SQUAD && x.ball < 2);
      // Parche con el balón = la guarda; nadie más la "guarda".
      CHECK((x.tactic[x.ball] == PATCH) == (x.outcome == Outcome::Quiet));
      if (x.outcome == Outcome::Saved)
        CHECK(x.rival == keeper(a.squad[1 - x.ball]));
    }
    // Estadísticas coherentes.
    const Stats &st = a.stats;
    CHECK(st.ball[0] + st.ball[1] == PLAYS && a.played == PLAYS);
    for (int side = 0; side < 2; ++side) {
      int scored = 0;
      for (uint8_t g : st.scored[side]) scored += g;
      CHECK(scored == st.goals[side]);
      CHECK(st.goals[side] + st.saves[1 - side] == st.shots[side]);
    }
    const Stats before = a.stats;   // Terminado: play() ya no cambia nada
    a.play(ATTACK, ATTACK);
    CHECK(a.played == PLAYS && a.stats.goals[0] == before.goals[0] &&
          a.stats.ball[1] == before.ball[1]);
  }
  Match c, d;                       // Otra semilla, otro partido
  c.start(flat(50), rivalSquad(1), 1);
  d.start(flat(50), rivalSquad(1), 2);
  int differ = 0;
  for (int i = 0; i < PLAYS; ++i) {
    const Play x = c.play(ATTACK, PRESS), y = d.play(ATTACK, PRESS);
    differ += x.ball != y.ball || x.outcome != y.outcome || x.actor != y.actor;
  }
  CHECK(differ > 0);

  // La CPU castiga repetir: contra "siempre Atacar" elige Contragolpe más.
  int counters = 0, total = 0;
  for (int n = 0; n < 300; ++n) {
    Match m;
    m.start(flat(30), rivalSquad(n), n);
    while (!m.over()) {
      const Tactic cpu = m.cpuTactic();
      counters += m.played > 0 && cpu == COUNTER;
      total += m.played > 0;
      m.play(ATTACK, cpu);
    }
  }
  // Esperado: ADAPT_PERCENT + un cuarto del resto (al azar).
  CHECK(counters * 100 > total * (ADAPT_PERCENT + (100 - ADAPT_PERCENT) / 8));

  // Balance (jugadores simulados): la plantilla y la táctica pesan;
  // goles por partido razonables.
  const Tally zero = series(flat(0), TACTIC_COUNT, TACTIC_COUNT);
  const Tally mid = series(flat(30), TACTIC_COUNT, TACTIC_COUNT);
  const Tally full = series(flat(50), TACTIC_COUNT, TACTIC_COUNT);
  const Tally reads = series(flat(0), READS, TACTIC_COUNT);
  const Tally attack = series(flat(0), ATTACK, TACTIC_COUNT);
  printf("BALANCE 0:%d/%d lee:%d atacar:%d 30:%d 50:%d goles:%d\n", zero.won,
         zero.lost, reads.won, attack.won, mid.won, full.won, mid.goals);
  CHECK(zero.won < mid.won && mid.won < full.won);
  CHECK(zero.won > 50 && full.won < 900);    // Nadie gana o pierde siempre
  CHECK(mid.goals > 1500 && mid.goals < 5000); // 1.5-5 goles por partido
  // Lo normal en el evento: estampa sin editar. La primera Copa no se pierde
  // casi siempre; leer a la CPU se nota y repetir Atacar se castiga.
  CHECK(zero.won > 200 && zero.lost < 500);
  CHECK(reads.won > zero.won + 70);
  CHECK(attack.won < zero.won - 100);
  // Con plantillas iguales, la táctica que gana gana más.
  const Tally win = series(rivalSquad(77), COUNTER, ATTACK);
  const Tally lose = series(rivalSquad(77), ATTACK, COUNTER);
  CHECK(win.won > lose.won + 200);
  return failures == 0 ? 0 : 1;
}
"""


FUTBOLITO = r"""
#include <stdio.h>
#include "games/futbolito.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

using namespace futbolito;

static bool same(const Ball &a, const Ball &b) {
  return a.row == b.row && a.col == b.col && a.dir == b.dir &&
         a.drift == b.drift;
}

// Un partido con el balón y las barras puestos a mano (sin saque).
static Match at(Ball b, int8_t player, int8_t cpu, uint64_t seed = 1) {
  Match m;
  m.start(seed);
  m.ball = b;
  m.shift[PLAYER] = player;
  m.shift[CPU] = cpu;
  return m;
}

// Columna en la que el balón llegará a la fila `row` si nadie lo toca (lo
// que el jugador ve venir en la pantalla); la actual si va al otro lado.
static int8_t predict(Ball b, int8_t row) {
  if (b.dir == 0 || sign(row - b.row) != b.dir) return b.col;
  while (b.row != row) roll(b);
  return b.col;
}

// Jugadores simulados. lag = ticks que ve tarde el balón (la e-paper
// va un tick atrás); aim = pone el muñeco donde va a llegar el balón (si no,
// donde lo ve); eager = patea en todos los ticks (si no, cuando ve el balón
// en una barra suya).
struct Profile { bool plays; int lag; bool aim; bool eager; };
struct Tally { int won, lost, ticks, goals; };
static Input decide(const Profile &p, const Ball &v, int8_t from) {
  if (!p.plays) return {0, false};
  const int8_t dir = v.dir != 0 ? v.dir : forward(rodAt(v.row)->side);
  const Rod &rod = dir > 0 && v.row > ROD[PLAYER_FORWARDS].row
                       ? ROD[PLAYER_KEEPER] : ROD[PLAYER_FORWARDS];
  const int8_t col = p.aim ? predict({v.row, v.col, dir, v.drift}, rod.row)
                           : v.col;
  const Rod *here = rodAt(v.row);
  const bool kick = p.eager || (here != nullptr && here->side == PLAYER);
  return {reach(rod, col, from), kick};
}
static Tally series(Profile p, int n) {
  Tally t = {0, 0, 0, 0};
  for (int i = 0; i < n; ++i) {
    Match m;
    m.start(i * 2654435761u);
    Ball seen[2] = {m.ball, m.ball};  // [0] = el de hace un tick
    while (!m.over()) {
      const Input in = decide(p, seen[p.lag > 0 ? 0 : 1], m.shift[PLAYER]);
      seen[0] = seen[1];
      m.step(in);
      seen[1] = m.ball;
    }
    t.won += m.winner() == 0;
    t.lost += m.winner() == 1;
    t.ticks += m.ticks;
    t.goals += m.goals[PLAYER] + m.goals[CPU];
  }
  return t;
}

int main() {
  // Cancha de 7 filas: 0 portería CPU, 1 su portero, 2 tus delanteros,
  // 3 centro, 4 delanteros CPU, 5 tu portero, 6 tu portería.
  CHECK(ROWS == 7 && CENTER_ROW == 3 && ROD[PLAYER_KEEPER].row == 5);
  // Barras: muñecos y a dónde llegan.
  CHECK(dollColumn(ROD[PLAYER_KEEPER], 0, 0) == CENTER_COLUMN);
  CHECK(covers(ROD[PLAYER_FORWARDS], 0, 0) && covers(ROD[PLAYER_FORWARDS], 0, 4)
        && !covers(ROD[PLAYER_FORWARDS], 0, 1));
  CHECK(covers(ROD[CPU_FORWARDS], 1, 1) && covers(ROD[CPU_FORWARDS], 1, 3));
  for (int8_t c = 0; c < COLUMNS; ++c)
    for (const Rod &r : ROD)
      for (int8_t from = -MAX_SHIFT; from <= MAX_SHIFT; ++from) {
        const int8_t s = reach(r, c, from);  // Toda columna se alcanza
        CHECK(s >= -MAX_SHIFT && s <= MAX_SHIFT && covers(r, s, c));
      }
  CHECK(reach(ROD[PLAYER_FORWARDS], 2, 2) == 2);   // El más cercano
  CHECK(reach(ROD[PLAYER_FORWARDS], 2, -1) == -2);
  CHECK(rodAt(0) == nullptr && rodAt(3) == nullptr &&
        rodAt(5) == &ROD[PLAYER_KEEPER]);

  // Inclinación: zona muerta 80, paso 120, histéresis 30 mg.
  CHECK(tiltShift(0, 0, 80, 120, 30) == 0 && tiltShift(79, 0, 80, 120, 30) == 0);
  CHECK(tiltShift(80, 0, 80, 120, 30) == 1 && tiltShift(-80, 0, 80, 120, 30) == -1);
  CHECK(tiltShift(200, 0, 80, 120, 30) == 2 && tiltShift(900, 0, 80, 120, 30) == 2);
  CHECK(tiltShift(60, 1, 80, 120, 30) == 1);    // Histéresis: se sostiene...
  CHECK(tiltShift(49, 1, 80, 120, 30) == 0);    // ...hasta 30 mg abajo
  CHECK(tiltShift(175, 2, 80, 120, 30) == 2 && tiltShift(169, 2, 80, 120, 30) == 1);
  CHECK(tiltShift(175, 1, 80, 120, 30) == 1);   // Subir no usa la histéresis
  CHECK(tiltShift(-60, 1, 80, 120, 30) == 0);   // Al otro lado, sin histéresis
  CHECK(tiltShift(-900, 2, 80, 120, 30) == -2);

  // Patada: sale hacia arriba con la deriva de la barra (shift +1 → +1).
  Match m = at({5, 3, 1, 0}, 0, 0);
  Step s = m.step({1, true});
  CHECK(s.events == KICK && s.side == PLAYER);
  CHECK(same(m.ball, {4, 4, -1, 1}) && m.shift[PLAYER] == 1);
  // Bloqueo: sin patada lo frena un tick; luego rebote débil derecho...
  m = at({5, 1, 1, -1}, -1, 0);
  s = m.step({-1, false});
  CHECK(s.events == BLOCK && s.side == PLAYER && same(m.ball, {5, 1, 0, 0}));
  s = m.step({0, false});                          // (aunque se quite)
  CHECK(s.events == 0 && same(m.ball, {4, 1, -1, 0}));
  // ...o, frenado, se patea en el tick siguiente.
  m = at({5, 1, 1, 0}, -1, 0);
  CHECK(m.step({-1, false}).events == BLOCK);
  s = m.step({-1, true});
  CHECK(s.events == KICK && same(m.ball, {4, 0, -1, -1}));
  // Patear sin el balón no hace nada; el muñeco que no está no frena: gol.
  m = at({5, 0, 1, 0}, 0, 0);
  s = m.step({0, true});
  CHECK(s.events == GOAL && s.side == CPU && m.goals[CPU] == 1);
  CHECK(m.ball.row == ROWS - 1);
  s = m.step({2, true});                           // Saque de quien recibió
  CHECK(s.events == KICKOFF && s.side == PLAYER && m.ball.row == CENTER_ROW &&
        m.ball.col == CENTER_COLUMN && m.ball.dir == -1 && m.shift[PLAYER] == 0);
  // El balón propio que va hacia adelante pasa entre los muñecos.
  m = at({2, 2, -1, 0}, 0, 0);
  CHECK(m.step({0, false}).events == 0 && same(m.ball, {1, 2, -1, 0}));
  // Rebote en la banda (y la entrada se recorta a ±MAX_SHIFT).
  m = at({3, 4, -1, 1}, 0, 0);
  s = m.step({9, false});
  CHECK(s.events == WALL && same(m.ball, {2, 3, -1, -1}) &&
        m.shift[PLAYER] == MAX_SHIFT);
  // Gol en la portería de la CPU, entrando desde la banda.
  m = at({1, 0, -1, -1}, 0, 2);                    // Portero CPU en la col 4
  s = m.step({0, false});
  CHECK(s.events == (WALL | GOAL) && s.side == PLAYER && m.goals[PLAYER] == 1);
  CHECK(m.ball.row == 0 && m.ball.col == 1);
  CHECK(m.step({0, false}).events == KICKOFF && m.ball.dir == 1);

  // CPU: con el balón en su muñeco patea ~KICK_PERCENT con deriva al azar;
  // si no, lo frena.
  int kicks = 0, blocks = 0, drifts[3] = {};
  for (int n = 0; n < 2000; ++n) {
    Match c = at({4, 2, -1, 0}, 0, 0, n);
    const Step x = c.step({0, false});
    CHECK(x.side == CPU);
    kicks += (x.events & KICK) != 0;
    blocks += x.events == BLOCK;
    if (x.events & KICK) {
      CHECK(c.ball.dir == 1 && c.ball.row == 5);
      ++drifts[c.ball.drift + 1];
    }
  }
  CHECK(kicks * 100 > 2000 * (KICK_PERCENT - 5) &&
        kicks * 100 < 2000 * (KICK_PERCENT + 5) && kicks + blocks == 2000);
  CHECK(drifts[0] > kicks / 5 && drifts[1] > kicks / 5 && drifts[2] > kicks / 5);
  // Se acerca una columna al balón con ~REACT_PERCENT.
  int moved = 0;
  for (int n = 0; n < 1000; ++n) {
    Match c = at({3, 0, -1, 0}, 0, 2, n);
    c.step({0, false});
    CHECK(c.shift[CPU] == 1 || c.shift[CPU] == 2);
    moved += c.shift[CPU] == 1;
  }
  CHECK(moved > 10 * (REACT_PERCENT - 5) && moved < 10 * (REACT_PERCENT + 5));
  // Barra que vigila: la que va a recibir el balón; el frenado sale hacia
  // adelante de quien lo frenó.
  CHECK(&Match::cpuTarget({3, 0, -1, 0}) == &ROD[CPU_KEEPER]);
  CHECK(&Match::cpuTarget({3, 0, 1, 0}) == &ROD[CPU_FORWARDS]);
  CHECK(&Match::cpuTarget({4, 0, -1, 0}) == &ROD[CPU_FORWARDS]);
  CHECK(&Match::cpuTarget({2, 0, 0, 0}) == &ROD[CPU_KEEPER]);
  CHECK(&Match::cpuTarget({1, 0, 0, 0}) == &ROD[CPU_FORWARDS]);

  // Tiempo: termina en MAX_TICKS y luego step() no cambia nada.
  Match t;
  t.start(5);
  int guard = 0;
  while (!t.over() && ++guard < 1000) t.step({(int8_t)(guard % 5 - 2), false});
  CHECK(t.over() && t.ticks <= MAX_TICKS);
  const Ball before = t.ball;
  CHECK(t.step({0, true}).events == 0 && same(t.ball, before));

  // Determinista: misma semilla y mismas entradas, mismo partido; en
  // cualquier partido todo queda dentro de la cancha.
  game::Rng in(3);
  int differ = 0;
  for (int n = 0; n < 300; ++n) {
    Match a, b, d;
    a.start(n * 7919u);
    b.start(n * 7919u);
    d.start(n * 7919u + 1);
    while (!a.over()) {
      const Input x = {(int8_t)((int)in.below(5) - MAX_SHIFT), in.chance(50)};
      const Step p = a.step(x), q = b.step(x);
      d.step(x);
      CHECK(p.events == q.events && p.side == q.side && same(a.ball, b.ball) &&
            a.shift[CPU] == b.shift[CPU]);
      differ += !same(a.ball, d.ball);
      CHECK(a.ball.row >= 0 && a.ball.row < ROWS && a.ball.col >= 0 &&
            a.ball.col < COLUMNS && a.ball.drift >= -1 && a.ball.drift <= 1 &&
            a.ball.dir >= -1 && a.ball.dir <= 1);
      CHECK(a.shift[CPU] >= -MAX_SHIFT && a.shift[CPU] <= MAX_SHIFT);
      if (a.ball.dir == 0) CHECK(rodAt(a.ball.row) != nullptr);
    }
    CHECK(a.goals[0] <= GOALS_TO_WIN && a.goals[1] <= GOALS_TO_WIN);
    CHECK(a.ticks <= MAX_TICKS && a.winner() == b.winner());
  }
  CHECK(differ > 0);

  // Dificultad con jugadores simulados (x1000 de 2000 partidos).
  const int N = 2000;
  const Tally none = series({false, 0, false, false}, N);  // No toca nada
  // Ve la pantalla un tick tarde, adivina la deriva y patea cuando ve el
  // balón en su barra (ya frenado).
  const Tally late = series({true, 1, true, false}, N);
  const Tally best = series({true, 0, true, true}, N);    // Perfecto
  printf("FUTBOLITO ganadas %d/%d/%d perdidas %d/%d/%d ticks %d/%d/%d\n",
         none.won * 1000 / N, late.won * 1000 / N, best.won * 1000 / N,
         none.lost * 1000 / N, late.lost * 1000 / N, best.lost * 1000 / N,
         none.ticks / N, late.ticks / N, best.ticks / N);
  CHECK(none.lost * 1000 / N >= 900);
  CHECK(late.won * 1000 / N >= 400 && late.won * 1000 / N <= 600);
  CHECK(best.won * 1000 / N >= 800);
  // Partido medio ≤ 3 min: tick medido ~700 ms (refresco parcial) y ~1.5 s
  // de más por gol (refresco completo del saque).
  const Tally all[] = {none, late, best};
  for (const Tally &x : all)
    CHECK((x.ticks * 700LL + x.goals * 1500LL) / N <= 180000);
  return failures == 0 ? 0 : 1;
}
"""


MAZE = r"""
#include <stdio.h>
#include <string.h>
#include "games/engine.h"
#include "games/maze.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

using namespace maze;

static const Level CORNER = {8, 6,
                             "########"
                             "#S....O#"
                             "#####..#"
                             "#M.....#"
                             "#......#"
                             "########"};

// Jugador simulado: sigue el camino más corto, pero en cada tick, con
// `latePercent`, reacciona a la pelotita de hace `lag` ticks (la e-paper va
// atrás): en una vuelta sigue derecho de más.
struct Result { uint16_t ticks; uint8_t falls; bool done; };
static Result play(const Level &level, int lag, uint8_t latePercent = 100,
                   uint64_t seed = 1, int maxTicks = 400) {
  uint8_t dist[MAX_CELLS];
  distances(level, dist);
  game::Rng rng(seed);
  Run run;
  run.begin(level);
  Pos seen[4] = {run.ball, run.ball, run.ball, run.ball};  // [k] = hace k
  for (int t = 0; t < maxTicks && !run.done; ++t) {
    const Pos p = seen[rng.chance(latePercent) ? lag : 0];
    Dir best = NONE;
    uint8_t d = dist[p.y * level.w + p.x];
    for (uint8_t k = UP; k <= RIGHT; ++k) {
      const Pos n = next(p, static_cast<Dir>(k));
      const Cell c = cellAt(level, n);
      if (c != WALL && c != HOLE && dist[n.y * level.w + n.x] < d) {
        d = dist[n.y * level.w + n.x];
        best = static_cast<Dir>(k);
      }
    }
    run.step(best);
    for (int i = 3; i > 0; --i) seen[i] = seen[i - 1];
    seen[0] = run.ball;
  }
  return {run.ticks, run.falls, run.done};
}

int main() {
  // valid(): tamaño exacto, caracteres conocidos, borde cerrado, una S y
  // una M.
  CHECK(valid(CORNER));
  CHECK(!valid({3, 3, "###" "#S#" "###"}));             // Sin meta
  CHECK(!valid({4, 3, "####" "#SS#" "####"}));          // Dos S
  CHECK(!valid({4, 3, "####" "SM.#" "####"}));          // Borde abierto
  CHECK(!valid({4, 3, "####" "#SM#" "###"}));           // Corto
  CHECK(!valid({4, 3, "####" "#SM#" "#####"}));         // Largo
  CHECK(!valid({4, 3, "####" "#Sx#" "####"}));          // Carácter raro
  CHECK(valid({4, 3, "####" "#SM#" "####"}));
  CHECK(!valid({17, 3, nullptr}));
  Run bad;
  CHECK(!bad.begin({4, 3, "####" "#SS#" "####"}) && bad.done && bad.step(RIGHT).events == 0);

  // Los niveles del juego: bien formados, con camino de a lo más 30 pasos
  // (el refresco completo forzado llega cada 30 parciales), sin hoyo junto a
  // la S y el mundo (ancho del mapa) en orden. El jugador simulado, un tick
  // tarde la mitad de las veces: casi nunca cae en el mundo 1, más en cada
  // mundo, y en el último a lo más ~3 caídas por nivel.
  CHECK(LEVEL_COUNT > 0);
  int worldFalls[3] = {}, worldLevels[3] = {}, totalTicks = 0;
  for (uint8_t i = 0; i < LEVEL_COUNT; ++i) {
    const Level &l = LEVELS[i];
    const uint8_t p = par(l);
    if (!valid(l) || p == UNREACHABLE || p > 30)
      ++failures, printf("FAIL nivel %u par=%u\n", i + 1, p);
    if (valid(l)) {
      const Pos s = find(l, START);
      for (uint8_t k = UP; k <= RIGHT; ++k)
        if (cellAt(l, next(s, static_cast<Dir>(k))) == HOLE)
          ++failures, printf("FAIL nivel %u hoyo junto a la S\n", i + 1);
    }
    if (i > 0 && l.w < LEVELS[i - 1].w)
      ++failures, printf("FAIL nivel %u fuera de su mundo\n", i + 1);
    const int world = l.w <= 8 ? 0 : l.w <= 10 ? 1 : 2;
    int falls = 0, ticks = 0, done = 0;
    for (int s = 0; s < 200; ++s) {
      const Result x = play(l, 1, 50, s);
      falls += x.falls;
      ticks += x.ticks;
      done += x.done;
    }
    CHECK(done == 200);
    worldFalls[world] += falls;
    ++worldLevels[world];
    totalTicks += ticks / 200;
    printf("MAZE nivel %u %ux%u par=%u caidas=%d.%02d ticks=%d\n", i + 1, l.w,
           l.h, p, falls / 200, falls * 100 / 200 % 100, ticks / 200);
  }
  int prev = -1;
  for (int w = 0; w < 3; ++w) {
    if (worldLevels[w] == 0) continue;
    const int avg = worldFalls[w] * 100 / (200 * worldLevels[w]); // ×100
    printf("MAZE mundo %d caidas=%d.%02d\n", w + 1, avg / 100, avg % 100);
    CHECK(avg > prev);
    CHECK(w > 0 || avg < 100);
    CHECK(avg <= 350);
    prev = avg;
  }
  // Todo el juego en menos de 15 min a 0.86 s por tick.
  printf("MAZE total ticks=%d (%d s)\n", totalTicks, totalTicks * 86 / 100);
  CHECK(totalTicks * 86 / 100 < 15 * 60);

  // BFS: par = pasos mínimos de S a M sin pisar hoyos.
  CHECK(par(CORNER) == 4 + 2 + 4);  // →×4, ↓×2, ←×4
  CHECK(par({4, 3, "####" "#SM#" "####"}) == 1);
  CHECK(par({5, 3, "#####" "#SOM#" "#####"}) == UNREACHABLE);
  CHECK(cellAt(CORNER, {-1, 0}) == WALL && cellAt(CORNER, {8, 1}) == WALL);
  CHECK(find(CORNER, START) == (Pos{1, 1}) && find(CORNER, FINISH) == (Pos{1, 3}));

  // Reglas a mano.
  Run r;
  CHECK(r.begin(CORNER) && r.ball == (Pos{1, 1}) && !r.done);
  CHECK(r.step(NONE).events == 0 && r.ticks == 0);       // Derecho: nada
  CHECK(r.step(UP).events == BUMP && r.ball == (Pos{1, 1}) && r.ticks == 0);
  CHECK(r.step(RIGHT).events == MOVE && r.ball == (Pos{2, 1}));
  for (int i = 0; i < 3; ++i) r.step(RIGHT);
  CHECK(r.ball == (Pos{5, 1}));
  CHECK(r.step(RIGHT).events == (MOVE | FALL) && r.ball == r.start &&
        r.falls == 1 && r.ticks == 5);
  const Dir way[] = {RIGHT, RIGHT, RIGHT, RIGHT, DOWN, DOWN,
                     LEFT, LEFT, LEFT};
  for (Dir d : way) CHECK(r.step(d).events == MOVE);
  CHECK(r.step(LEFT).events == (MOVE | GOAL) && r.done &&
        r.ball == (Pos{1, 3}) && r.ticks == 15 && r.falls == 1);
  CHECK(r.step(UP).events == 0 && r.ticks == 15);        // Ya terminó
  CHECK(r.begin(CORNER) && r.ticks == 0 && r.falls == 0 && !r.done);

  // next(): la celda a la que apunta la flecha.
  CHECK(next({3, 3}, UP) == (Pos{3, 2}) && next({3, 3}, DOWN) == (Pos{3, 4}));
  CHECK(next({3, 3}, LEFT) == (Pos{2, 3}) && next({3, 3}, RIGHT) == (Pos{4, 3}));
  CHECK(next({3, 3}, NONE) == (Pos{3, 3}));

  // Estrellas.
  CHECK(stars(10, 10, 0) == 3 && stars(10, 9, 0) == 3);
  CHECK(stars(10, 10, 1) == 2 && stars(10, 11, 0) == 2 &&
        stars(10, 15, 0) == 2);
  CHECK(stars(10, 16, 0) == 1 && stars(10, 40, 3) == 1);

  // tiltDir: zona muerta 100, histéresis 30, margen 40.
  struct Row { int dx, dy; Dir cur, want; };
  const Row rows[] = {
      {0, 0, NONE, NONE},      {99, 0, NONE, NONE},
      {100, 0, NONE, RIGHT},   {-100, 0, NONE, LEFT},
      {0, 100, NONE, DOWN},    {0, -100, NONE, UP},
      {75, 0, RIGHT, RIGHT},   {69, 0, RIGHT, NONE},    // Histéresis
      {75, 0, LEFT, NONE},     {-75, 0, RIGHT, NONE},   // Solo la que se tenía
      {80, 0, NONE, NONE},
      {200, 170, DOWN, DOWN},  {200, 170, RIGHT, RIGHT}, // Casi diagonal
      {200, 170, NONE, RIGHT}, {170, 200, NONE, DOWN},
      {200, 170, UP, RIGHT},   {200, 150, DOWN, RIGHT}, // Fuera del margen
      {200, -190, UP, UP},     {-200, 90, DOWN, LEFT},
      {150, 80, DOWN, RIGHT},  // DOWN se suelta a 70: 80 aún vale, gana X
  };
  for (const Row &x : rows) {
    const Dir got = tiltDir(x.dx, x.dy, x.cur, 100, 30, 40);
    if (got != x.want) ++failures, printf("FAIL tilt %d %d %d -> %d (quería %d)\n",
                              x.dx, x.dy, x.cur, got, x.want);
  }
  // Ruido en el borde: ±15 mg alrededor de 100 no hace parpadear.
  Dir cur = NONE;
  int changes = 0;
  for (int i = 0; i < 200; ++i) {
    const Dir d = tiltDir(100 + (i % 2 ? 15 : -15), 0, cur, 100, 30, 40);
    changes += d != cur;
    cur = d;
  }
  CHECK(changes <= 1);
  // Ruido en la diagonal: no alterna entre ejes.
  cur = RIGHT;
  changes = 0;
  for (int i = 0; i < 200; ++i) {
    const int n = i % 2 ? 15 : -15;
    const Dir d = tiltDir(200 + n, 200 - n, cur, 100, 30, 40);
    changes += d != cur;
    cur = d;
  }
  CHECK(changes == 0);

  // Jugador simulado: sin retraso nunca cae y llega en par; si siempre
  // reacciona un tick tarde, cae una y otra vez en el hoyo de la esquina; si
  // solo a veces, termina con algunas caídas.
  const Result p0 = play(CORNER, 0), always = play(CORNER, 1);
  CHECK(p0.done && p0.falls == 0 && p0.ticks == par(CORNER));
  CHECK(!always.done && always.falls >= 10);
  for (int lag = 1; lag <= 2; ++lag) {
    int falls = 0, ticks = 0, done = 0;
    for (int s = 0; s < 200; ++s) {
      const Result x = play(CORNER, lag, 50, s);
      falls += x.falls;
      ticks += x.ticks;
      done += x.done;
    }
    printf("MAZE corner par=%d lag%d caidas=%d.%02d ticks=%d terminados=%d/200\n",
           par(CORNER), lag, falls / 200, falls * 100 / 200 % 100,
           ticks / 200, done);
    CHECK(done == 200 && falls > 0);
  }
  return failures == 0 ? 0 : 1;
}
"""


def build_and_run(program):
    with tempfile.TemporaryDirectory() as tmp:
        source, exe = Path(tmp, "t.cpp"), Path(tmp, "t")
        source.write_text(program)
        subprocess.run([CXX, "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        "-I", str(SRC), str(source), "-o", str(exe)],
                       check=True)
        return subprocess.run([str(exe)], capture_output=True, text=True)


def failures(run):
    return [l for l in run.stdout.splitlines() if l.startswith("FAIL")]


@unittest.skipUnless(CXX, "sin compilador de C++")
class EngineTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.run_ = build_and_run(PROGRAM)

    def test_checks(self):
        self.assertEqual(failures(self.run_), [])
        self.assertEqual(self.run_.returncode, 0)

    def test_rng_matches_reference(self):
        rows = [l.split() for l in self.run_.stdout.splitlines()
                if l.startswith("RNG")]
        self.assertEqual(len(rows), 5)
        for row in rows:
            seed, stream = int(row[1]), int(row[2])
            got = [int(x, 16) for x in row[3:]]
            self.assertEqual(got, pcg32(seed, stream, 8), row)

    def test_pcg32_demo_vector(self):
        # pcg32-demo (pcg-c-basic), semilla 42 y secuencia 54.
        self.assertEqual(pcg32(42, 54, 6),
                         [0xA15C02B7, 0x7B47F409, 0xBA1D3330, 0x83D2F293,
                          0xBFA4784B, 0xCBED606E])


@unittest.skipUnless(CXX, "sin compilador de C++")
class PenaltyTest(unittest.TestCase):
    def test_rules(self):
        run = build_and_run(PENALTY)
        self.assertEqual(failures(run), [])
        self.assertEqual(run.returncode, 0)


@unittest.skipUnless(CXX, "sin compilador de C++")
class CupTest(unittest.TestCase):
    def test_rules(self):
        run = build_and_run(CUP)
        self.assertEqual(failures(run), [])
        self.assertEqual(run.returncode, 0)


@unittest.skipUnless(CXX, "sin compilador de C++")
class FutbolitoTest(unittest.TestCase):
    def test_rules(self):
        run = build_and_run(FUTBOLITO)
        self.assertEqual(failures(run), [])
        self.assertEqual(run.returncode, 0)


@unittest.skipUnless(CXX, "sin compilador de C++")
class MazeTest(unittest.TestCase):
    def test_rules(self):
        run = build_and_run(MAZE)
        print(run.stdout)
        self.assertEqual(failures(run), [])
        self.assertEqual(run.returncode, 0)


if __name__ == "__main__":
    unittest.main()
