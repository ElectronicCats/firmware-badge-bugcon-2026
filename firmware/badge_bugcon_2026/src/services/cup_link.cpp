/**
 * @file cup_link.cpp
 * @brief Implementación de la sesión de la Copa por IR (F7.5).
 */
#include "cup_link.h"

#include <string.h>

#include "../config/badge_config.h"

namespace cup_link {
namespace {

using ir_frame::Frame;
using ir_frame::Type;

constexpr size_t HELLO_BYTES = 10; // sid, rid, badgeNo, nonce
constexpr size_t DATA_HEADER_BYTES = 6; // sid, rid, kind, index
constexpr size_t ACK_BYTES = 6;         // sid, rid, kind, index
constexpr uint8_t SQUAD0_COUNT = (cup::SQUAD + 1) / 2; // 3
constexpr uint8_t SQUAD1_COUNT = cup::SQUAD - SQUAD0_COUNT; // 2
// stats[4] + position + nickname, como una estampa resumida a lo que juega.
constexpr size_t PLAYER_BYTES = cup::STAT_COUNT + 1 + NAME_BYTES;
static_assert(DATA_HEADER_BYTES + SQUAD0_COUNT * PLAYER_BYTES <=
                  ir_frame::MAX_PAYLOAD,
              "la plantilla no cabe en una trama CUPDATA");

void put16(uint8_t *p, uint16_t value) {
  p[0] = value & 0xFF;
  p[1] = value >> 8;
}
void put32(uint8_t *p, uint32_t value) {
  put16(p, value & 0xFFFF);
  put16(p + 2, value >> 16);
}
uint16_t get16(const uint8_t *p) {
  return static_cast<uint16_t>(p[0] | p[1] << 8);
}
uint32_t get32(const uint8_t *p) {
  return get16(p) | static_cast<uint32_t>(get16(p + 2)) << 16;
}

// Comparación de tiempos de millis() que sobrevive al desborde.
bool reached(uint32_t now, uint32_t at) {
  return static_cast<int32_t>(now - at) >= 0;
}

// No es criptográfico (ver cup_link.h): alcanza para que ninguno escoja su
// número de la semilla después de ver el del otro en un juego de feria.
uint32_t scramble(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7FEB352Du;
  x ^= x >> 15;
  x *= 0x846CA68Bu;
  x ^= x >> 16;
  return x;
}

void packPlayer(uint8_t *dst, const cup::Player &p, const char *name) {
  memcpy(dst, p.stats, cup::STAT_COUNT);
  dst[cup::STAT_COUNT] = p.position;
  uint8_t *np = dst + cup::STAT_COUNT + 1;
  memset(np, 0, NAME_BYTES);
  memcpy(np, name, strnlen(name, NAME_BYTES));
}

void unpackPlayer(const uint8_t *src, cup::Player &p, char *nameOut) {
  memcpy(p.stats, src, cup::STAT_COUNT);
  p.position = src[cup::STAT_COUNT];
  const char *np = reinterpret_cast<const char *>(src + cup::STAT_COUNT + 1);
  const size_t n = strnlen(np, NAME_BYTES);
  memcpy(nameOut, np, n);
  nameOut[n] = '\0';
}

} // namespace

void Session::begin(uint16_t myBadgeNo, const cup::Squad &mine,
                     const Names &names, Random random) {
  myBadgeNo_ = myBadgeNo;
  mine_ = &mine;
  mineNames_ = &names;
  random_ = random;
}

void Session::setListening(bool on, uint32_t now, uint32_t forMs) {
  listening_ = on;
  listenTimed_ = on && forMs != 0;
  listenUntil_ = now + forMs;
  if (on) {
    result_ = Result::None;
  }
  if (state_ == State::Idle && on) {
    setState(State::Listening);
  } else if (state_ == State::Listening && !on) {
    setState(State::Idle);
  }
}

bool Session::search(uint32_t now) {
  if (state_ == State::Searching || state_ == State::Exchanging) {
    return false;
  }
  sid_ = randomId();
  rid_ = 0;
  nonce_ = random_ ? random_() : 0;
  step_ = Step::Hello;
  result_ = Result::None;
  searchUntil_ = now + cfg::cup_link::SEARCH_MS;
  lastProgressAt_ = now;
  buildHello(false);
  nextHelloAt_ = now;
  setState(State::Searching);
  return true;
}

void Session::cancel(uint32_t now) {
  if (state_ == State::Searching || state_ == State::Exchanging) {
    finish(Result::Cancelled, now);
  }
}

void Session::onFrame(const Frame &frame, uint32_t now) {
  switch (frame.type) {
  case Type::CupHello:
    if (frame.length >= HELLO_BYTES) {
      onHello(frame.payload, frame.length, now);
    }
    break;
  case Type::CupData:
    if (frame.length >= DATA_HEADER_BYTES && sidMatches(frame.payload)) {
      onData(frame.payload, frame.length, now);
    }
    break;
  case Type::CupAck:
    if (frame.length >= ACK_BYTES && sidMatches(frame.payload)) {
      onAck(frame.payload, frame.length, now);
    }
    break;
  default:
    break; // PING y los tipos de otras sesiones (ir_session) no son míos
  }
}

void Session::onTxDone(uint32_t now) {
  txInFlight_ = false;
  switch (lastOffered_) {
  case Sent::Hello:
    helloReplyPending_ = false;
    nextHelloAt_ = now + cfg::cup_link::RESEND_MS;
    break;
  case Sent::Ack:
    ackPending_ = false;
    break;
  case Sent::Data:
    outDataAt_ = now + cfg::cup_link::RESEND_MS;
    break;
  default:
    break;
  }
  lastOffered_ = Sent::None;
}

void Session::tick(uint32_t now, bool channelBusy) {
  (void)channelBusy;
  if (state_ == State::Searching && reached(now, searchUntil_)) {
    finish(Result::NotFound, now);
    return;
  }
  if (state_ == State::Listening && listenTimed_ &&
      reached(now, listenUntil_)) {
    listening_ = false;
    finish(Result::NotFound, now);
    return;
  }
  if (state_ != State::Exchanging) {
    return;
  }
  if (step_ == Step::Tactic && !haveMyTactic_) {
    progressed(now); // el jugador piensa su turno: no cuenta para el timeout
    return;
  }
  const uint32_t budget = step_ == Step::Tactic
                              ? cfg::cup_link::PLAY_TIMEOUT_MS
                              : cfg::cup_link::SESSION_MS;
  if (reached(now, lastProgressAt_ + budget)) {
    finish(Result::Timeout, now);
  }
}

const Frame *Session::outbox(uint32_t now, bool channelBusy) {
  if (txInFlight_ || channelBusy) {
    return nullptr;
  }
  if (helloReplyPending_) {
    lastOffered_ = Sent::Hello;
    return &outHello_;
  }
  if (state_ == State::Searching && reached(now, nextHelloAt_)) {
    buildHello(false);
    lastOffered_ = Sent::Hello;
    return &outHello_;
  }
  if (ackPending_) {
    lastOffered_ = Sent::Ack;
    return &outAck_;
  }
  if (haveLocalData_ && !myDataAcked_ && reached(now, outDataAt_)) {
    lastOffered_ = Sent::Data;
    return &outData_;
  }
  lastOffered_ = Sent::None;
  return nullptr;
}

void Session::taken(uint32_t) { txInFlight_ = true; }

bool Session::takeChanged() {
  const bool value = changed_;
  changed_ = false;
  return value;
}

bool Session::takeFinished() {
  const bool value = finished_;
  finished_ = false;
  return value;
}

void Session::submitTactic(cup::Tactic tactic, uint32_t now) {
  if (step_ != Step::Tactic || haveMyTactic_) {
    return;
  }
  myTactic_ = tactic;
  haveMyTactic_ = true;
  uint8_t *p = outData_.payload;
  put16(p, sid_);
  put16(p + 2, rid_);
  p[4] = wireKind(Step::Tactic);
  p[5] = playIndex_;
  p[6] = static_cast<uint8_t>(tactic);
  outData_.type = Type::CupData;
  outData_.seq = 0;
  outData_.length = 7;
  haveLocalData_ = true;
  myDataAcked_ = false;
  outDataAt_ = now;
  progressed(now);
}

bool Session::takePlay(cup::Tactic &side0, cup::Tactic &side1, uint32_t now) {
  if (step_ != Step::Tactic || !playReady_) {
    return false;
  }
  side0 = mySide_ == 0 ? myTactic_ : peerTactic_;
  side1 = mySide_ == 0 ? peerTactic_ : myTactic_;
  ++playIndex_;
  if (playIndex_ >= cup::PLAYS) {
    step_ = Step::Done;
    finish(Result::Ok, now);
  } else {
    resetStepFlags();
  }
  return true;
}

// --- Privadas ----------------------------------------------------------------

void Session::setState(State state) {
  if (state != state_) {
    state_ = state;
    changed_ = true;
  }
}

void Session::finish(Result result, uint32_t) {
  result_ = result;
  finished_ = true;
  changed_ = true;
  helloReplyPending_ = false;
  // No se toca ackPending_/outAck_: si quedó un ACK por mandar (p. ej. el de
  // la última jugada), el otro lo sigue esperando aunque yo ya haya
  // terminado; outbox() lo manda igual (máxima prioridad) y onTxDone() lo
  // apaga solo. Si no había ninguno pendiente, esto no cambia nada.
  haveLocalData_ = false;
  // Done, no Hello: un reenvío tardío del último ACK que el otro no vio
  // (cree que no se lo mandé) debe seguir pareciendo "ya pasado" para que
  // onData() lo vuelva a confirmar; con Hello se vería "adelantado" y se
  // ignoraría, dejando al otro esperando ese ACK para siempre. search() y
  // onHello() ponen el paso que toca al empezar la siguiente sesión.
  step_ = Step::Done;
  setState(listening_ ? State::Listening : State::Idle);
}

void Session::resolveSide() {
  mySide_ = myBadgeNo_ != peerBadgeNo_ ? (myBadgeNo_ < peerBadgeNo_ ? 0 : 1)
                                       : (nonce_ <= peerNonce_ ? 0 : 1);
  squad_[mySide_] = *mine_;
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    const char *name = (*mineNames_)[i];
    const size_t n = strnlen(name, NAME_BYTES);
    memcpy(names_[mySide_][i], name, n);
    names_[mySide_][i][n] = '\0';
  }
}

void Session::resetStepFlags() {
  haveLocalData_ = false;
  myDataAcked_ = false;
  peerDataSeen_ = false;
  if (step_ == Step::Tactic) {
    haveMyTactic_ = false;
    havePeerTactic_ = false;
    playReady_ = false;
  }
}

void Session::buildHello(bool reply) {
  outHello_.type = Type::CupHello;
  outHello_.seq = 0;
  outHello_.length = HELLO_BYTES;
  uint8_t *p = outHello_.payload;
  put16(p, sid_);
  put16(p + 2, reply ? rid_ : 0);
  put16(p + 4, myBadgeNo_);
  put32(p + 6, nonce_);
}

void Session::buildData(uint32_t now) {
  uint8_t *p = outData_.payload;
  put16(p, sid_);
  put16(p + 2, rid_);
  p[4] = wireKind(step_);
  p[5] = 0;
  size_t len = DATA_HEADER_BYTES;
  switch (step_) {
  case Step::Squad0:
    for (uint8_t i = 0; i < SQUAD0_COUNT; ++i) {
      packPlayer(p + len, mine_->players[i], (*mineNames_)[i]);
      len += PLAYER_BYTES;
    }
    break;
  case Step::Squad1:
    for (uint8_t i = 0; i < SQUAD1_COUNT; ++i) {
      packPlayer(p + len, mine_->players[SQUAD0_COUNT + i],
                 (*mineNames_)[SQUAD0_COUNT + i]);
      len += PLAYER_BYTES;
    }
    break;
  case Step::SeedCommit:
    put32(p + len, scramble(mySeedPart_));
    len += 4;
    break;
  case Step::SeedReveal:
    put32(p + len, mySeedPart_);
    len += 4;
    break;
  default:
    break;
  }
  outData_.type = Type::CupData;
  outData_.seq = 0;
  outData_.length = static_cast<uint8_t>(len);
  haveLocalData_ = true;
  myDataAcked_ = false;
  outDataAt_ = now;
}

void Session::queueAck(Step step, uint8_t index) {
  uint8_t *p = outAck_.payload;
  put16(p, sid_);
  put16(p + 2, rid_);
  p[4] = wireKind(step);
  p[5] = index;
  outAck_.type = Type::CupAck;
  outAck_.seq = 0;
  outAck_.length = ACK_BYTES;
  ackPending_ = true;
}

void Session::onHello(const uint8_t *p, size_t, uint32_t now) {
  const uint16_t sid = get16(p);
  const uint16_t rid = get16(p + 2);
  const uint16_t badgeNo = get16(p + 4);
  const uint32_t nonce = get32(p + 6);
  if (rid != 0) {
    // Respuesta a mi búsqueda.
    if (state_ != State::Searching || sid != sid_) {
      return;
    }
    rid_ = rid;
    peerBadgeNo_ = badgeNo;
    peerNonce_ = nonce;
    resolveSide();
    step_ = Step::Squad0;
    resetStepFlags();
    buildData(now);
    setState(State::Exchanging);
    progressed(now);
    return;
  }
  // Búsqueda del otro, nueva o repetida (no vio mi primera respuesta).
  const bool sameSession = state_ == State::Exchanging && sid == sid_;
  if (!sameSession) {
    if (!listening_ || state_ == State::Exchanging) {
      return; // No espero a nadie o ya juego con otro badge
    }
    listening_ = false; // Un partido es de dos: al terminar, Idle
    sid_ = sid;
    rid_ = randomId();
    peerBadgeNo_ = badgeNo;
    peerNonce_ = nonce;
    nonce_ = random_ ? random_() : 0;
    resolveSide();
    step_ = Step::Squad0;
    resetStepFlags();
    buildData(now);
    setState(State::Exchanging);
  }
  buildHello(true);
  helloReplyPending_ = true;
  progressed(now);
}

void Session::onData(const uint8_t *p, size_t length, uint32_t now) {
  const uint8_t kind = p[4];
  const uint8_t index = p[5];
  const Step s = stepOfWireKind(kind);
  const bool current =
      s == step_ && (s != Step::Tactic || index == playIndex_);
  const bool past = static_cast<uint8_t>(s) < static_cast<uint8_t>(step_) ||
                     (s == step_ && s == Step::Tactic && index < playIndex_);
  if (!current && !past) {
    // Adelantado a mi paso (el otro ya recibió mi ACK y avanzó antes que
    // yo): lo ignoro sin contestar. Si contestara, el otro dejaría de
    // reenviarlo y yo nunca tendría este dato cuando llegue a este paso.
    return;
  }
  queueAck(s, index); // Contesto, aunque sea un reenvío de un paso ya pasado
  progressed(now);
  if (!current) {
    return; // Viejo: ya lo tenía, solo confirmo de nuevo
  }
  const uint8_t *data = p + DATA_HEADER_BYTES;
  switch (s) {
  case Step::Squad0:
    if (length < DATA_HEADER_BYTES + SQUAD0_COUNT * PLAYER_BYTES) {
      return;
    }
    for (uint8_t i = 0; i < SQUAD0_COUNT; ++i) {
      unpackPlayer(data + i * PLAYER_BYTES, squad_[peerSide()].players[i],
                   names_[peerSide()][i]);
    }
    peerDataSeen_ = true;
    break;
  case Step::Squad1:
    if (length < DATA_HEADER_BYTES + SQUAD1_COUNT * PLAYER_BYTES) {
      return;
    }
    for (uint8_t i = 0; i < SQUAD1_COUNT; ++i) {
      unpackPlayer(data + i * PLAYER_BYTES,
                   squad_[peerSide()].players[SQUAD0_COUNT + i],
                   names_[peerSide()][SQUAD0_COUNT + i]);
    }
    peerDataSeen_ = true;
    break;
  case Step::SeedCommit:
    if (length < DATA_HEADER_BYTES + 4) {
      return;
    }
    peerSeedCommit_ = get32(data);
    peerDataSeen_ = true;
    break;
  case Step::SeedReveal: {
    if (length < DATA_HEADER_BYTES + 4) {
      return;
    }
    const uint32_t value = get32(data);
    if (scramble(value) != peerSeedCommit_) {
      finish(Result::Rejected, now);
      return;
    }
    peerSeedPart_ = value;
    peerDataSeen_ = true;
    break;
  }
  case Step::Tactic:
    if (length < DATA_HEADER_BYTES + 1) {
      return;
    }
    peerTactic_ = static_cast<cup::Tactic>(data[0] % cup::TACTIC_COUNT);
    havePeerTactic_ = true;
    peerDataSeen_ = true;
    break;
  default:
    return;
  }
  advance(now);
}

void Session::onAck(const uint8_t *p, size_t, uint32_t now) {
  const uint8_t kind = p[4];
  const uint8_t index = p[5];
  const Step s = stepOfWireKind(kind);
  if (s != step_ || (s == Step::Tactic && index != playIndex_) ||
      !haveLocalData_) {
    return;
  }
  myDataAcked_ = true;
  progressed(now);
  advance(now); // Sin efecto en Step::Tactic: ese paso lo resuelve playReady_
}

bool Session::sidMatches(const uint8_t *p) const {
  return get16(p) == sid_ && get16(p + 2) == rid_;
}

void Session::advance(uint32_t now) {
  if (step_ == Step::Done) {
    return;
  }
  if (!myDataAcked_ || !peerDataSeen_) {
    return;
  }
  switch (step_) {
  case Step::Squad0:
    step_ = Step::Squad1;
    resetStepFlags();
    buildData(now);
    break;
  case Step::Squad1:
    step_ = Step::SeedCommit;
    resetStepFlags();
    mySeedPart_ = random_ ? random_() : 0;
    buildData(now);
    break;
  case Step::SeedCommit:
    step_ = Step::SeedReveal;
    resetStepFlags();
    buildData(now);
    break;
  case Step::SeedReveal:
    seed_ = mySeedPart_ ^ peerSeedPart_;
    step_ = Step::Tactic;
    playIndex_ = 0;
    resetStepFlags();
    break;
  case Step::Tactic:
    // El otro ya tiene la mía (ack) y yo la suya: la jugada queda resuelta
    // para takePlay(), que avanza playIndex_ cuando la app ya la consumió.
    playReady_ = true;
    break;
  default:
    break;
  }
  progressed(now);
}

uint16_t Session::randomId() {
  uint16_t id = 0;
  while (id == 0) {
    id = static_cast<uint16_t>(random_ ? random_() : 1);
  }
  return id;
}

} // namespace cup_link
