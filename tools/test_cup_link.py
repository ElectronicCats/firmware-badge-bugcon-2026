#!/usr/bin/env python3
"""
test_cup_link.py — Prueba en la PC de la Copa por IR (F7.5,
firmware/badge_bugcon_2026/src/services/cup_link.{h,cpp}): compila el
protocolo (cup_link.cpp + ir_frame.cpp, sin Arduino) con un simulador de dos
badges que se mandan sus cup_link::Session::outbox() en un canal half-duplex
con pérdidas al azar (como la simulación de ir_session en la sesión 13), y
compara en la PC lo que cada "badge" entiende: plantillas, semilla y, con
games/cup.h, el partido jugada por jugada.

Esto es lo que pide F7.5 ("intercambio de plantillas y simulación
determinista verificada: mismo resultado en ambos badges en 1000 semillas")
sin necesitar un segundo badge real: ambos lados corren el mismo código,
tal cual compila para el firmware, exchanging tramas ir_frame::Frame.

Uso (biblioteca estándar + un compilador de C++ en el PATH):
  python3 -m unittest tools/test_cup_link.py -v
"""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent / "firmware/badge_bugcon_2026"
SRC = ROOT / "src"
# cup_link.h incluye ir_frame.h, que incluye config/badge_config.h (el
# firmware de verdad lo necesita completo); éste solo usa Arduino.h por
# HIGH/LOW (cfg::epaper::BUSY_ACTIVE_LEVEL), así que un stub mínimo basta
# para compilar la lógica en la PC sin el core de Arduino.
STUBS = Path(__file__).resolve().parent / "pc_stubs"
CXX = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")

# Simulador: dos cup_link::Session (A busca, B escucha) sobre un canal
# half-duplex con una probabilidad de pérdida por trama; ambos "juegan" sus
# tácticas apenas les toca (sin retraso: aquí se prueba el protocolo, no el
# ritmo humano, que se prueba en el DevKit). Tras terminar, compara
# plantillas, nombres y semilla, y reproduce el partido en dos cup::Match
# independientes (uno por lado) para comprobar que el resultado es idéntico.
PROGRAM = r"""
#include <stdio.h>
#include <string.h>
#include "games/cup.h"
#include "services/cup_link.h"
#include "services/ir_frame.h"

using cup_link::Session;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

static unsigned long long rngState = 1;
uint32_t randomWord() {
  rngState = rngState * 6364136223846793005ULL + 1442695040888963407ULL;
  return static_cast<uint32_t>(rngState >> 33);
}
static int randPercent() { return static_cast<int>(randomWord() % 100); }

void randomSquad(cup::Squad &s, char names[cup::SQUAD][cup_link::NAME_BYTES]) {
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    for (uint8_t st = 0; st < cup::STAT_COUNT; ++st) {
      s.players[i].stats[st] = static_cast<uint8_t>(randomWord() % 100);
    }
    s.players[i].position = i;
    char buf[24];
    snprintf(buf, sizeof(buf), "J%u-%lu", i,
             static_cast<unsigned long>(randomWord() % 100000));
    memset(names[i], 0, cup_link::NAME_BYTES);
    memcpy(names[i], buf, strnlen(buf, cup_link::NAME_BYTES));
  }
}

// Canal half-duplex con una trama a la vez; el que transmite no se oye a sí
// mismo ocupado (su RX se apaga), el otro sí, como services/ir_link.
struct Link {
  Session a, b;
  uint32_t now = 0;
  bool inFlight = false;
  uint8_t from = 0;
  ir_frame::Frame frame;
  uint32_t deliverAt = 0;
  bool drop = false;
  int lossPercent = 0;

  bool busyFor(uint8_t who) const { return inFlight && who != from; }

  void step() {
    ++now;
    const bool busyA = busyFor(0);
    const bool busyB = busyFor(1);
    a.tick(now, busyA);
    b.tick(now, busyB);
    if (inFlight) {
      if (now >= deliverAt) {
        if (!drop) {
          (from == 0 ? b : a).onFrame(frame, now);
        }
        (from == 0 ? a : b).onTxDone(now);
        inFlight = false;
      }
      return;
    }
    const ir_frame::Frame *fa = a.outbox(now, busyA);
    if (fa != nullptr) {
      frame = *fa;
      from = 0;
      a.taken(now);
      inFlight = true;
      deliverAt = now + 30; // "tiempo en el aire" simulado
      drop = randPercent() < lossPercent;
      return;
    }
    const ir_frame::Frame *fb = b.outbox(now, busyB);
    if (fb != nullptr) {
      frame = *fb;
      from = 1;
      b.taken(now);
      inFlight = true;
      deliverAt = now + 30;
      drop = randPercent() < lossPercent;
    }
  }
};

// true si terminó bien y las plantillas/semilla/jugadas de los dos badges
// coinciden; false con cualquier FAIL (ya impreso).
bool runScenario(int lossPercent) {
  cup::Squad squadA, squadB;
  char namesA[cup::SQUAD][cup_link::NAME_BYTES];
  char namesB[cup::SQUAD][cup_link::NAME_BYTES];
  randomSquad(squadA, namesA);
  randomSquad(squadB, namesB);
  uint16_t badgeA = 1 + randomWord() % 400;
  uint16_t badgeB = 1 + randomWord() % 400;
  if (badgeB == badgeA) {
    badgeB = badgeA + 1;
  }

  Link link;
  link.lossPercent = lossPercent;
  link.a.begin(badgeA, squadA, namesA, randomWord);
  link.b.begin(badgeB, squadB, namesB, randomWord);
  CHECK(link.a.search(0));
  link.b.setListening(true, 0);

  cup::Tactic playsA0[cup::PLAYS], playsA1[cup::PLAYS];
  cup::Tactic playsB0[cup::PLAYS], playsB1[cup::PLAYS];
  uint8_t gotA = 0, gotB = 0;

  uint32_t steps = 0;
  for (; steps < 1200000 && (link.a.result() == cup_link::Result::None ||
                             link.b.result() == cup_link::Result::None);
       ++steps) {
    link.step();
    if (link.a.needTactic()) {
      link.a.submitTactic(
          static_cast<cup::Tactic>(randomWord() % cup::TACTIC_COUNT),
          link.now);
    }
    if (link.b.needTactic()) {
      link.b.submitTactic(
          static_cast<cup::Tactic>(randomWord() % cup::TACTIC_COUNT),
          link.now);
    }
    cup::Tactic t0, t1;
    if (gotA < cup::PLAYS && link.a.takePlay(t0, t1, link.now)) {
      playsA0[gotA] = t0;
      playsA1[gotA] = t1;
      ++gotA;
    }
    if (gotB < cup::PLAYS && link.b.takePlay(t0, t1, link.now)) {
      playsB0[gotB] = t0;
      playsB1[gotB] = t1;
      ++gotB;
    }
  }
  CHECK(steps < 1200000); // No se quedó pegado
  CHECK(link.a.result() == cup_link::Result::Ok);
  CHECK(link.b.result() == cup_link::Result::Ok);
  if (link.a.result() != cup_link::Result::Ok ||
      link.b.result() != cup_link::Result::Ok) {
    return false;
  }
  CHECK(link.a.seed() == link.b.seed());
  CHECK(link.a.mySide() != link.b.mySide());
  CHECK(gotA == cup::PLAYS);
  CHECK(gotB == cup::PLAYS);
  for (uint8_t side = 0; side < 2; ++side) {
    for (uint8_t i = 0; i < cup::SQUAD; ++i) {
      const cup::Player &pa = link.a.squadOf(side).players[i];
      const cup::Player &pb = link.b.squadOf(side).players[i];
      CHECK(memcmp(pa.stats, pb.stats, cup::STAT_COUNT) == 0);
      CHECK(pa.position == pb.position);
      CHECK(strcmp(link.a.nameOf(side, i), link.b.nameOf(side, i)) == 0);
    }
  }

  cup::Match matchA, matchB;
  matchA.start(link.a.squadOf(0), link.a.squadOf(1), link.a.seed());
  matchB.start(link.b.squadOf(0), link.b.squadOf(1), link.b.seed());
  for (uint8_t i = 0; i < cup::PLAYS; ++i) {
    CHECK(playsA0[i] == playsB0[i]);
    CHECK(playsA1[i] == playsB1[i]);
    const cup::Play pa = matchA.play(playsA0[i], playsA1[i]);
    const cup::Play pb = matchB.play(playsB0[i], playsB1[i]);
    CHECK(pa.outcome == pb.outcome);
    CHECK(pa.actor == pb.actor);
    CHECK(pa.rival == pb.rival);
    CHECK(pa.ball == pb.ball);
  }
  CHECK(memcmp(&matchA.stats, &matchB.stats, sizeof(cup::Stats)) == 0);
  // Escucha de un partido: al terminar, B no acepta a un tercero.
  CHECK(!link.b.listening());
  CHECK(link.b.state() == cup_link::State::Idle);
  return failures == 0;
}

// Esperar a otro badge con límite: a los forMs, NotFound e Idle.
void listenTimeout() {
  cup::Squad squad = {};
  char names[cup::SQUAD][cup_link::NAME_BYTES] = {};
  Session s;
  s.begin(7, squad, names, randomWord);
  s.setListening(true, 100, 1000);
  s.tick(1099, false);
  CHECK(s.state() == cup_link::State::Listening);
  s.tick(1100, false);
  CHECK(s.state() == cup_link::State::Idle);
  CHECK(s.result() == cup_link::Result::NotFound);
  CHECK(!s.listening());
}

int main() {
  // 1000 semillas sin pérdidas (F7.5: "mismo resultado en ambos badges en
  // 1000 semillas") + un lote más chico con un canal ruidoso, para probar
  // los reintentos y el ACK adelantado (cada quien insiste con lo suyo
  // hasta que le llega el ACK del otro).
  for (int i = 0; i < 1000; ++i) {
    rngState = 0x9E3779B97F4A7C15ULL + static_cast<unsigned long long>(i);
    if (!runScenario(0)) {
      printf("FAIL escenario %d (sin perdidas)\n", i);
    }
  }
  for (int i = 0; i < 60; ++i) {
    rngState = 0xD1B54A32D192ED03ULL + static_cast<unsigned long long>(i);
    if (!runScenario(20)) {
      printf("FAIL escenario %d (20%% de perdidas)\n", i);
    }
  }
  for (int i = 0; i < 40; ++i) {
    rngState = 0x2545F4914F6CDD1DULL + static_cast<unsigned long long>(i);
    if (!runScenario(35)) {
      printf("FAIL escenario %d (35%% de perdidas)\n", i);
    }
  }
  listenTimeout();
  printf("ESCENARIOS 1100\n");
  return failures == 0 ? 0 : 1;
}
"""


def build_and_run(program):
    with tempfile.TemporaryDirectory() as tmp:
        source, exe = Path(tmp, "t.cpp"), Path(tmp, "t")
        source.write_text(program)
        subprocess.run(
            [CXX, "-std=c++17", "-Wall", "-Wextra", "-Werror",
             "-I", str(STUBS), "-I", str(SRC),
             str(source), str(SRC / "services/cup_link.cpp"),
             str(SRC / "services/ir_frame.cpp"), "-o", str(exe)],
            check=True)
        return subprocess.run([str(exe)], capture_output=True, text=True)


def failures(run):
    return [l for l in run.stdout.splitlines() if l.startswith("FAIL")]


@unittest.skipUnless(CXX, "sin compilador de C++")
class CupLinkTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.run_ = build_and_run(PROGRAM)

    def test_protocol_and_determinism(self):
        self.assertEqual(failures(self.run_), [], self.run_.stdout)
        self.assertEqual(self.run_.returncode, 0, self.run_.stdout)

    def test_ran_all_scenarios(self):
        self.assertIn("ESCENARIOS 1100", self.run_.stdout)


if __name__ == "__main__":
    unittest.main()
