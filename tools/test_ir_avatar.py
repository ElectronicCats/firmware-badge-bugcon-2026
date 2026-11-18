#!/usr/bin/env python3
"""
test_ir_avatar.py — Prueba en la PC del avatar por IR
(firmware/badge_bugcon_2026/src/services/ir_avatar.{h,cpp} junto con la
estampa de ir_session.{h,cpp}): compila el código tal cual va al badge (sin
Arduino) con un simulador de dos badges sobre un canal half-duplex que cuenta
el **tiempo en el aire real de cada trama** (ir_frame::encode, no un tiempo
fijo), con pérdidas al azar por trama, una ráfaga de pérdidas (alguien que
se mueve) y un tercer badge que manda un HELLO en medio.

Comprueba:
  - la reducción 96×96 → 64×64, el CRC y la negociación (tabla de casos);
  - el HELLO: 10 B sin oferta (idéntico al de siempre) y 13 B con ella;
  - que ninguna trama de datos lleve más de 50 % de unos (polaridad);
  - que el avatar recibido sea idéntico al enviado, en los dos sentidos;
  - que el avatar no cambie el resultado de la estampa: cada caso corre dos
    veces con la misma semilla, con y sin la fase, y los resultados iguales;
  - que ninguna fase pase del tope de cfg::ir::POSTURE_MS;
  - los casos "viejo ↔ nuevo", "los dos sin avatar", "solo uno ofrece", "ya
    tengo el tuyo" y "maestro de villa" (solo transmite).
Imprime una tabla (líneas ROW) con éxito y p50/p95/p99/máximo en segundos.

Uso (biblioteca estándar + un compilador de C++ en el PATH):
  python3 -m unittest tools/test_ir_avatar.py -v
  python3 tools/test_ir_avatar.py          # solo la tabla
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent / "firmware/badge_bugcon_2026"
SRC = ROOT / "src"
STUBS = Path(__file__).resolve().parent / "pc_stubs"
CXX = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
CASES = 1000

PROGRAM = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include "services/ir_avatar.h"
#include "services/ir_frame.h"
#include "services/ir_session.h"

using ir_frame::Frame;
using ir_frame::Type;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

// --- Aleatorios: splitmix64 ---------------------------------------------------
static uint64_t rs = 1;
static uint64_t mix(uint64_t z) {
  z += 0x9E3779B97F4A7C15ULL;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}
uint32_t randomWord() { rs = mix(rs); return static_cast<uint32_t>(rs >> 16); }
static uint32_t hashOf(uint64_t seed, uint64_t k) { return mix(seed * 7919 + k) >> 20; }

// --- Imágenes ------------------------------------------------------------------
// 96×96 con una proporción de unos (blanco) y cuadros de 2 px para parecerse a
// un tramado; las claras (casi todo 1) son el peor caso en el aire.
static void randomSource(uint8_t *img, int percentOnes) {
  memset(img, 0, cfg::card::AVATAR_BYTES);
  for (size_t y = 0; y < 96; ++y) {
    for (size_t x = 0; x < 96; ++x) {
      static uint8_t cell[48][48];
      if (x % 2 == 0 && y % 2 == 0) {
        cell[y / 2][x / 2] = static_cast<uint8_t>(randomWord() % 100 < static_cast<uint32_t>(percentOnes));
      }
      if (cell[y / 2][x / 2]) {
        img[y * 12 + x / 8] |= 0x80 >> (x % 8);
      }
    }
  }
}

static double density(const uint8_t *img, size_t bytes) {
  size_t ones = 0;
  for (size_t i = 0; i < bytes; ++i) ones += __builtin_popcount(img[i]);
  return static_cast<double>(ones) / (8.0 * bytes);
}

static void unitTests() {
  uint8_t src[cfg::card::AVATAR_BYTES], a[ir_avatar::BYTES], b[ir_avatar::BYTES];
  CHECK(ir_avatar::CHUNKS == 6);
  for (int p : {0, 10, 35, 50, 80, 100}) {
    randomSource(src, p);
    ir_avatar::reduce(src, a);
    ir_avatar::reduce(src, b);
    CHECK(memcmp(a, b, sizeof(a)) == 0);
    const double din = density(src, sizeof(src)), dout = density(a, sizeof(a));
    CHECK(dout > din - 0.02 && dout < din + 0.02);
    CHECK(ir_avatar::crcOf(a) != 0);
  }
  // Blanco y negro puros se conservan; la mitad izquierda blanca también.
  memset(src, 0xFF, sizeof(src));
  ir_avatar::reduce(src, a);
  for (uint8_t v : a) CHECK(v == 0xFF);
  memset(src, 0x00, sizeof(src));
  ir_avatar::reduce(src, a);
  for (uint8_t v : a) CHECK(v == 0x00);
  for (size_t y = 0; y < 96; ++y) {
    for (size_t x = 0; x < 12; ++x) src[y * 12 + x] = x < 6 ? 0xFF : 0x00;
  }
  ir_avatar::reduce(src, a);
  for (size_t y = 0; y < 64; ++y) {
    CHECK(a[y * 8 + 0] == 0xFF && a[y * 8 + 3] == 0xFF);
    CHECK(a[y * 8 + 4] == 0x00 && a[y * 8 + 7] == 0x00);
  }

  // Negociación: caps de los dos, algo que ofrecer, "ya tengo el tuyo", maestro.
  using ir_avatar::negotiate;
  const uint8_t C = ir_avatar::CAP_AVATAR;
  CHECK(negotiate(C, 5, true, C, 7, 0).run);
  CHECK(negotiate(C, 5, true, C, 7, 0).receive);
  CHECK(!negotiate(0, 5, true, C, 7, 0).run);           // yo apagado
  CHECK(!negotiate(C, 5, true, 0, 0, 0).run);           // el otro, firmware viejo
  CHECK(!negotiate(C, 0, true, C, 0, 0).run);           // nadie ofrece
  CHECK(negotiate(C, 0, true, C, 7, 0).receive);        // solo él ofrece
  CHECK(negotiate(C, 5, true, C, 0, 0).run);
  CHECK(!negotiate(C, 5, true, C, 0, 0).receive);       // yo ofrezco, él no
  CHECK(!negotiate(C, 5, true, C, 7, 7).receive);       // ya tengo el tuyo
  CHECK(negotiate(C, 5, true, C, 7, 6).receive);        // el tuyo cambió
  CHECK(!negotiate(C, 5, false, C, 7, 0).receive);      // maestro: no recibe
  CHECK(negotiate(C, 5, false, C, 7, 0).run);
}

// --- Simulador -------------------------------------------------------------------
struct Node {
  card::Card card = {};
  ir_session::Session st;
  ir_avatar::Session av;
  uint8_t caps = 0;        // lo que anuncia mi HELLO
  uint16_t crc = 0;
  uint8_t image[ir_avatar::BYTES] = {};
  bool canReceive = true;
  uint16_t haveCrc = 0;    // el que ya guardo del otro
  // resultado
  bool stampFinished = false;
  ir_session::Result stampResult = ir_session::Result::None;
  uint32_t stampAt = 0;
  bool avStarted = false;
  bool wantsRx = false;
  bool avFinished = false;
  uint32_t avAt = 0;
  ir_avatar::Result avResult = ir_avatar::Result::None;
  bool rx = false, delivered = false;
  uint8_t rxImage[ir_avatar::BYTES] = {};
  uint32_t startedAt = 0;
  uint32_t airMs = 0;
};

struct Scenario {
  int lossPercent = 0;
  bool burst = false;      // una ráfaga de 1..3 s en la que todo se pierde
  bool interferer = false; // un HELLO de un tercero en medio
  bool avatars = true;     // false: los dos sin la capacidad
  bool aOffers = true, bBoth = true;
  bool aCaps = true, bCaps = true;
  bool aHasAvatar = true, bHasAvatar = true;
  bool aHaveB = false, bHaveA = false; // "ya tengo el tuyo"
  bool bMaster = false;
  uint8_t aLightPercent = 0, bLightPercent = 0; // 0 = al azar
};

struct Outcome {
  bool stampOk;
  ir_session::Result resA, resB;
  bool avRan;       // hubo fase en alguno
  bool aGotB, bGotA;
  bool aSent, bSent;
  bool abortedOk;
  uint32_t endMs;   // desde el HELLO contestado de A hasta que ambos terminan
  uint32_t stampMs;
  uint32_t aStarted;
  bool anyCap;
  size_t helloBytes;
  uint32_t avAfterStampMs; // lo que la fase suma después de la estampa
  ir_avatar::Result avA, avB;
  uint8_t aRecv, bRecv, aSentChunks, bSentChunks;
  uint32_t aAvMs, bAvMs, aStampAt, bStampAt, intfAt, burstFrom, burstTo, aStart, bStart;
};

static uint32_t airtimeMs(const Frame &f) {
  uint16_t d[cfg::ir::MAX_PULSES];
  const size_t n = ir_frame::encode(f, ir_frame::DEFAULT_TIMING, d, cfg::ir::MAX_PULSES);
  uint32_t us = 0;
  for (size_t i = 0; i < n; ++i) us += d[i];
  return (us + 999) / 1000;
}

struct Sim {
  Node n[2];
  uint32_t now = 0;
  uint64_t seed = 0;
  Scenario sc;
  // trama en el aire
  bool txActive = false;
  int from = 0;
  bool fromAv = false;
  Frame frame = {};
  uint32_t txEnd = 0;
  bool txBad = false;
  uint32_t quiet[2] = {0, 0};
  bool pend = false;
  Frame pframe = {};
  int pto = 0;
  uint32_t pAt = 0;
  bool pbad = false;
  uint32_t txCount = 0;
  // intruso
  uint32_t intfAt = 0, intfEnd = 0;
  bool intfActive = false, intfDone = false;
  Frame intfFrame = {};
  // ráfaga
  uint32_t burstFrom = 0, burstTo = 0;
  size_t helloBytes = 0;
  bool polarityOk = true;

  void startAvatar(int i) {
    Node &me = n[i], &o = n[1 - i];
    const ir_session::Peer &peer = me.st.peer();
    const ir_avatar::Plan plan = ir_avatar::negotiate(me.caps, me.crc, me.canReceive, peer.caps, peer.avatarCrc, me.haveCrc);
    me.wantsRx = plan.receive;
    (void)o;
    if (!plan.run) return;
    me.st.setListening(false, now);
    ir_avatar::Params p = {};
    p.initiator = me.st.initiator();
    p.sid = me.st.sid();
    p.rid = me.st.rid();
    p.startedAt = me.st.startedAt();
    p.mine = me.crc != 0 ? me.image : nullptr;
    p.receive = plan.receive;
    p.peerCrc = peer.avatarCrc;
    me.avStarted = me.av.start(p, now);
  }

  void tickNode(int i, bool busy) {
    Node &me = n[i];
    me.st.tick(now, busy);
    me.av.tick(now, busy);
    checkFinished(i);
  }

  // Lo que hará ir_link cada vez que la estampa o el avatar terminan.
  void checkFinished(int i) {
    Node &me = n[i];
    if (me.st.takeFinished()) {
      me.stampFinished = true;
      me.stampResult = me.st.result();
      me.stampAt = now;
      if (me.stampResult == ir_session::Result::Ok) startAvatar(i);
    }
    if (me.av.takeFinished()) {
      me.avFinished = true;
      me.avAt = now;
      me.avResult = me.av.result();
      me.rx = me.av.received();
      me.delivered = me.av.delivered();
      if (me.rx) memcpy(me.rxImage, me.av.image(), ir_avatar::BYTES);
    }
  }

  bool finished() const {
    for (int i = 0; i < 2; ++i) {
      if (!n[i].stampFinished) return false;
      if (n[i].avStarted && !n[i].avFinished) return false;
    }
    return true;
  }

  void deliver(int to, const Frame &f) {
    n[to].st.onFrame(f, now);
    checkFinished(to); // un AVDATA puede cerrar la estampa de quien contestó
    n[to].av.onFrame(f, now);
    checkFinished(to);
  }

  void step() {
    ++now;
    if (sc.interferer && !intfActive && !intfDone && now >= intfAt) {
      intfActive = true;
      if (txActive) txBad = true; // choca con la que está en el aire
    }
    if (intfActive && now >= intfEnd) {
      intfActive = false;
      intfDone = true;
      deliver(0, intfFrame);
      deliver(1, intfFrame);
    }
    const bool busy[2] = {(txActive && from != 0) || intfActive,
                          (txActive && from != 1) || intfActive};
    tickNode(0, busy[0]);
    tickNode(1, busy[1]);
    if (txActive && now >= txEnd) {
      txActive = false;
      quiet[from] = now + cfg::ir::TX_GAP_MS;
      n[from].st.onTxDone(now);
      n[from].av.onTxDone(now);
      pend = true;
      pframe = frame;
      pto = 1 - from;
      pAt = now + cfg::ir::FRAME_GAP_US / 1000; // el RX cierra la trama tras 10 ms de silencio
      pbad = txBad;
    }
    if (pend && now >= pAt) {
      pend = false;
      if (!pbad) deliver(pto, pframe);
    }
    if (txActive) return;
    for (int i = 0; i < 2 && !txActive; ++i) {
      if (now < quiet[i]) continue;
      const Frame *f = n[i].st.outbox(now, busy[i]);
      bool isAv = false;
      if (f == nullptr) {
        f = n[i].av.outbox(now, busy[i]);
        isAv = f != nullptr;
      }
      if (f == nullptr) continue;
      frame = *f;
      from = i;
      fromAv = isAv;
      if (isAv) n[i].av.taken(now); else n[i].st.taken(now);
      const uint32_t air = airtimeMs(frame);
      n[i].airMs += air;
      txActive = true;
      txEnd = now + air;
      txBad = hashOf(seed, 1000 + txCount++) % 100 < static_cast<uint32_t>(sc.lossPercent) ||
              (sc.burst && now < burstTo && txEnd > burstFrom);
      if (intfActive) txBad = true; // (no pasa: escuchó antes de hablar)
      if (getenv("AVTRACE") && isAv && static_cast<uint64_t>(atoi(getenv("AVTRACE"))) == seed) {
        printf("  t=%u %c idx=%02x ack=%02x len=%u air=%u %s\n", now, i ? 'B' : 'A', frame.payload[4],
               frame.payload[5], frame.length, air, txBad ? "LOST" : "ok");
      }
      if (frame.type == Type::Hello && frame.length >= 10 && helloBytes == 0) helloBytes = frame.length;
      if (isAv && frame.length > ir_avatar::HEADER_BYTES) {
        size_t ones = 0;
        const size_t len = frame.length - ir_avatar::HEADER_BYTES;
        for (size_t k = 0; k < len; ++k) ones += __builtin_popcount(frame.payload[ir_avatar::HEADER_BYTES + k]);
        if (2 * ones > 8 * len) polarityOk = false;
      }
    }
  }
};

static void fillImage(Node &nd, bool has, int lightPercent) {
  uint8_t src[cfg::card::AVATAR_BYTES];
  randomSource(src, lightPercent != 0 ? lightPercent : 10 + static_cast<int>(randomWord() % 85));
  ir_avatar::reduce(src, nd.image);
  nd.crc = has ? ir_avatar::crcOf(nd.image) : 0;
}

static Outcome runCase(uint64_t seed, const Scenario &sc, bool avatarsOn) {
  rs = mix(seed);
  static Sim sim;
  sim = Sim();
  sim.seed = seed;
  sim.sc = sc;
  Node &a = sim.n[0], &b = sim.n[1];
  a.card.version = b.card.version = card::VERSION;
  a.card.badgeNo = 10;
  b.card.badgeNo = sc.bMaster ? 903 : 20;
  a.st.begin(&a.card, randomWord);
  b.st.begin(&b.card, randomWord);
  a.av.begin(randomWord);
  b.av.begin(randomWord);
  fillImage(a, sc.aHasAvatar, sc.aLightPercent);
  fillImage(b, sc.bHasAvatar, sc.bLightPercent);
  a.canReceive = true;
  b.canReceive = !sc.bMaster;
  a.caps = avatarsOn && sc.aCaps ? ir_avatar::CAP_AVATAR : 0;
  b.caps = avatarsOn && sc.bCaps ? ir_avatar::CAP_AVATAR : 0;
  if (a.caps != 0 || avatarsOn) {
    // El HELLO solo lleva la oferta si hay capacidad.
    a.st.setAvatarOffer(a.caps, a.crc);
    b.st.setAvatarOffer(b.caps, b.crc);
  }
  if (sc.aHaveB) a.haveCrc = b.crc;
  if (sc.bHaveA) b.haveCrc = a.crc;
  if (sc.burst) {
    sim.burstFrom = 1500 + hashOf(seed, 1) % 15000;
    sim.burstTo = sim.burstFrom + 1000 + hashOf(seed, 2) % 2000;
  }
  if (sc.interferer && hashOf(seed, 3) % 3 == 0) {
    sim.intfAt = 2000 + hashOf(seed, 4) % 20000;
    sim.intfFrame.type = Type::Hello;
    sim.intfFrame.seq = 1;
    sim.intfFrame.length = 13;
    memset(sim.intfFrame.payload, 0x5A, 13);
    sim.intfFrame.payload[0] = 0x77;
    sim.intfFrame.payload[2] = 0;
    sim.intfFrame.payload[3] = 0;
    sim.intfEnd = sim.intfAt + airtimeMs(sim.intfFrame);
  } else {
    sim.sc.interferer = false;
  }
  b.st.setListening(true, 0);
  CHECK(a.st.search(0));
  while (sim.now < 90000 && !sim.finished()) sim.step();

  Outcome o = {};
  o.resA = a.stampResult;
  o.resB = b.stampResult;
  o.stampOk = a.stampResult == ir_session::Result::Ok && b.stampResult == ir_session::Result::Ok;
  o.avRan = a.avStarted || b.avStarted;
  o.aGotB = a.rx && memcmp(a.rxImage, b.image, ir_avatar::BYTES) == 0;
  o.bGotA = b.rx && memcmp(b.rxImage, a.image, ir_avatar::BYTES) == 0;
  CHECK(!a.rx || o.aGotB); // un avatar recibido nunca llega distinto
  CHECK(!b.rx || o.bGotA);
  o.aSent = a.delivered;
  o.bSent = b.delivered;
  CHECK(sim.polarityOk);
  o.aStarted = a.st.startedAt();
  uint32_t end = std::max(a.stampAt, b.stampAt);
  if (a.avStarted) end = std::max(end, a.avAt);
  if (b.avStarted) end = std::max(end, b.avAt);
  o.endMs = end - a.st.startedAt();
  o.stampMs = std::max(a.stampAt, b.stampAt) - a.st.startedAt();
  o.avAfterStampMs = end - std::max(a.stampAt, b.stampAt);
  o.avA = a.avResult;
  o.avB = b.avResult;
  o.aRecv = a.av.chunksReceived();
  o.bRecv = b.av.chunksReceived();
  o.aSentChunks = a.av.chunksSent();
  o.bSentChunks = b.av.chunksSent();
  o.aAvMs = a.avAt - a.st.startedAt();
  o.bAvMs = b.avAt - b.st.startedAt();
  o.aStampAt = a.stampAt; o.bStampAt = b.stampAt; o.intfAt = sim.sc.interferer ? sim.intfAt : 0;
  o.burstFrom = sim.burstFrom; o.burstTo = sim.burstTo; o.aStart = a.st.startedAt(); o.bStart = b.st.startedAt();
  o.helloBytes = sim.helloBytes;
  o.anyCap = a.caps || b.caps;
  // El tope: ninguna fase pasa de POSTURE_MS desde su propio HELLO contestado.
  if (a.avStarted) CHECK(a.avAt - a.st.startedAt() <= cfg::ir::POSTURE_MS);
  if (b.avStarted) CHECK(b.avAt - b.st.startedAt() <= cfg::ir::POSTURE_MS);
  return o;
}

static uint32_t pct(std::vector<uint32_t> v, double q) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[std::min(v.size() - 1, static_cast<size_t>(q * (v.size() - 1) + 0.5))];
}

// Un punto de la tabla: n casos, con la fase y sin ella (la estampa no cambia).
static void row(const char *name, Scenario sc, int n, uint64_t base, bool bothWays) {
  int stampOk = 0, stampBase = 0, avBoth = 0, avAny = 0, ran = 0, capped = 0, mismatch = 0;
  int aGot = 0, bGot = 0, dbg = 0;
  std::vector<uint32_t> total, extra, stampOnly;
  for (int i = 0; i < n; ++i) {
    const uint64_t seed = base + i;
    const Outcome on = runCase(seed, sc, true);
    const Outcome off = runCase(seed, sc, false);
    stampOk += on.stampOk;
    stampBase += off.stampOk;
    if (on.resA != off.resA || on.resB != off.resB) {
      ++mismatch;
      if (mismatch < 4) printf("FAIL estampa distinta en %s caso %d: %s/%s vs %s/%s\n", name, i,
          ir_session::resultName(on.resA), ir_session::resultName(on.resB),
          ir_session::resultName(off.resA), ir_session::resultName(off.resB));
    }
    if (on.stampOk && on.avRan) {
      ++ran;
      aGot += on.aGotB;
      bGot += on.bGotA;
      avBoth += on.aGotB && on.bGotA;
      if (getenv("AVDEBUG") && !(on.aGotB && on.bGotA) && dbg++ < 12) {
        printf("DBG %s caso %d: A %s rx=%u tx=%u %ums | B %s rx=%u tx=%u %ums\n", name, i,
               ir_avatar::resultName(on.avA), on.aRecv, on.aSentChunks, on.aAvMs,
               ir_avatar::resultName(on.avB), on.bRecv, on.bSentChunks, on.bAvMs);
        printf("    stampA=%u stampB=%u startB=%u intf=%u burst=%u..%u\n", on.aStampAt, on.bStampAt, on.bStart, on.intfAt, on.burstFrom, on.burstTo);
      }
      avAny += on.aGotB || on.bGotA;
      total.push_back(on.endMs);
      extra.push_back(on.avAfterStampMs);
    } else if (on.stampOk) {
      stampOnly.push_back(on.endMs);
    }
  }
  CHECK(mismatch == 0);
  CHECK(stampOk == stampBase);
  (void)bothWays; (void)capped; (void)avAny;
  printf("ROW %s n=%d stamp=%d base=%d ran=%d aGotB=%d bGotA=%d both=%d "
         "p50=%u p95=%u p99=%u max=%u extra50=%u extra95=%u stampOnly95=%u\n",
         name, n, stampOk, stampBase, ran, aGot, bGot, avBoth, pct(total, 0.5),
         pct(total, 0.95), pct(total, 0.99), pct(total, 1.0), pct(extra, 0.5),
         pct(extra, 0.95), pct(stampOnly, 0.95));
}

// El HELLO: 10 B sin oferta (el de siempre) y 13 B con ella; un firmware viejo
// lo lee igual (solo mira los 10 primeros).
static void helloTests() {
  Scenario sc;
  const Outcome off = runCase(1, sc, false);
  CHECK(off.helloBytes == 10);
  const Outcome on = runCase(1, sc, true);
  CHECK(on.helloBytes == 13);
  CHECK(on.stampOk && off.stampOk);
}

int main() {
  unitTests();
  helloTests();
  const int N = __CASES__;
  Scenario s;
  row("sin_perdidas", s, N, 1000, true);
  for (int loss : {10, 15, 20, 25, 35}) {
    Scenario l;
    l.lossPercent = loss;
    char name[32];
    snprintf(name, sizeof(name), "perdidas_%d", loss);
    row(name, l, N, 100000 + loss * 10000, true);
  }
  Scenario r;
  r.lossPercent = 10;
  r.burst = true;
  row("rafaga_10", r, N, 300000, true);
  Scenario t = r;
  t.interferer = true;
  row("rafaga_tercero_10", t, N, 400000, true);
  Scenario light;
  light.aLightPercent = light.bLightPercent = 95; // los dos claros: peor caso en el aire
  light.lossPercent = 15;
  row("claros_15", light, N, 500000, true);

  // Compatibilidad.
  Scenario oldB;     // B es un firmware viejo (sin capacidad): HELLO de 10 B
  oldB.bCaps = false;
  row("viejo_B", oldB, N / 5, 600000, false);
  Scenario oldA = oldB;
  oldA.bCaps = true;
  oldA.aCaps = false;
  row("viejo_A", oldA, N / 5, 610000, false);
  Scenario none;
  none.aHasAvatar = none.bHasAvatar = false;
  row("sin_avatares", none, N / 5, 620000, false);
  Scenario onlyA;
  onlyA.bHasAvatar = false;
  row("solo_A_ofrece", onlyA, N / 5, 630000, false);
  Scenario onlyB;
  onlyB.aHasAvatar = false;
  row("solo_B_ofrece", onlyB, N / 5, 640000, false);
  Scenario have;
  have.aHaveB = have.bHaveA = true;
  row("ya_tengo_el_tuyo", have, N / 5, 650000, false);
  Scenario haveL = have;
  haveL.lossPercent = 15;
  row("ya_tengo_el_tuyo_15", haveL, N / 5, 655000, false);
  Scenario master;
  master.bMaster = true;
  row("maestro_B", master, N / 5, 660000, false);
  Scenario masterHave = master;
  masterHave.aHaveB = true;
  row("maestro_ya_tengo", masterHave, N / 5, 670000, false);

  printf("FALLAS %d\n", failures);
  return failures == 0 ? 0 : 1;
}
"""


def build_and_run(cases=CASES):
    with tempfile.TemporaryDirectory() as tmp:
        source, exe = Path(tmp, "t.cpp"), Path(tmp, "t")
        source.write_text(PROGRAM.replace("__CASES__", str(cases)))
        subprocess.run(
            [CXX, "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(STUBS), "-I", str(SRC), str(source),
             str(SRC / "services/ir_avatar.cpp"),
             str(SRC / "services/ir_session.cpp"),
             str(SRC / "services/ir_frame.cpp"), "-o", str(exe)],
            check=True)
        return subprocess.run([str(exe)], capture_output=True, text=True)


def rows(run):
    table = {}
    for line in run.stdout.splitlines():
        m = re.match(r"ROW (\S+) (.*)", line)
        if m:
            table[m.group(1)] = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", m.group(2))}
    return table


@unittest.skipUnless(CXX, "sin compilador de C++")
class IrAvatarTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.run_ = build_and_run()
        cls.rows = rows(cls.run_)

    def test_no_failures(self):
        fails = [l for l in self.run_.stdout.splitlines() if l.startswith("FAIL")]
        self.assertEqual(fails, [], self.run_.stdout)
        self.assertEqual(self.run_.returncode, 0, self.run_.stdout)

    def test_stamp_unchanged_by_avatar_phase(self):
        for name, r in self.rows.items():
            self.assertEqual(r["stamp"], r["base"], name)

    def test_budget(self):
        # El tope duro es 30 s del HELLO de cada uno; entre los dos, +1 s de
        # diferencia de arranque (la meta de AV6: ninguno pasa de 31 s).
        for name, r in self.rows.items():
            self.assertLessEqual(r["max"], 31000, name)
        # Con el canal limpio los dos avatares cruzan en unos 14 s o menos.
        clean = self.rows["sin_perdidas"]
        self.assertEqual(clean["both"], clean["n"])
        self.assertLessEqual(clean["max"], 16000)

    def test_already_have_yours_is_fast(self):
        r = self.rows["ya_tengo_el_tuyo"]
        self.assertEqual(r["ran"], r["n"])
        self.assertLessEqual(r["extra95"], 1000)

    def test_compat_without_phase(self):
        for name in ("viejo_A", "viejo_B", "sin_avatares"):
            r = self.rows[name]
            self.assertEqual(r["ran"], 0, name)
            self.assertEqual(r["stamp"], r["base"], name)


if __name__ == "__main__":
    import sys
    if len(sys.argv) > 1 and sys.argv[1] == "table":
        out = build_and_run(int(sys.argv[2]) if len(sys.argv) > 2 else CASES)
        print(out.stdout)
    else:
        unittest.main()
