/**
 * @file ir_session.cpp
 * @brief Máquina de estados del intercambio BugBeam.
 */
#include "ir_session.h"

#include <string.h>

namespace ir_session {
namespace {

using ir_frame::Frame;
using ir_frame::Type;

constexpr size_t IDS_BYTES = 4; // sid, rid
constexpr size_t HELLO_BYTES = IDS_BYTES + 2 + 4;
constexpr size_t HELLO_AVATAR_BYTES = HELLO_BYTES + 1 + 2;
constexpr size_t CARD_BYTES = IDS_BYTES + sizeof(card::Card) + TOKEN_BYTES;
static_assert(CARD_BYTES + SHARE_BYTES <= ir_frame::MAX_PAYLOAD,
              "la estampa con el tiro no cabe");

enum NackReason : uint8_t { BAD_CARD = 1 };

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

} // namespace

const char *stateName(State state) {
  constexpr const char *NAMES[] = {"idle", "listening", "searching",
                                   "exchanging"};
  return NAMES[static_cast<size_t>(state)];
}

const char *resultName(Result result) {
  constexpr const char *NAMES[] = {"none",    "ok",       "not-found",
                                   "timeout", "rejected", "cancelled"};
  return NAMES[static_cast<size_t>(result)];
}

void Session::begin(const card::Card *mine, Random random, Token token) {
  mine_ = mine;
  random_ = random;
  token_ = token;
}

void Session::setListening(bool on, uint32_t) {
  listening_ = on;
  // A media búsqueda o intercambio, el cambio aplica al terminar.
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
  initiator_ = true;
  sid_ = randomId();
  rid_ = 0;
  nonce_ = random_();
  haveCard_ = false;
  peer_ = {};
  result_ = Result::None;
  waiting_ = false;
  finishAfterTx_ = Result::None;
  searchUntil_ = now + cfg::ir::SEARCH_MS;
  startedAt_ = now;
  setState(State::Searching);
  queueHello(now, false);
  return true;
}

void Session::cancel(uint32_t now) {
  if (state_ == State::Searching || state_ == State::Exchanging) {
    finish(Result::Cancelled, now);
  }
}

void Session::onFrame(const Frame &frame, uint32_t now) {
  switch (frame.type) {
  case Type::Hello:
    if (frame.length >= HELLO_BYTES) {
      onHello(frame.payload, frame.length, now);
    }
    break;
  case Type::Card:
    if (frame.length >= CARD_BYTES && matches(frame.payload)) {
      onCard(frame.payload, frame.length, now);
    }
    break;
  case Type::Ack:
    if (frame.length >= IDS_BYTES && matches(frame.payload) && !initiator_ &&
        haveCard_) {
      peer_.confirmed = true;
      finish(Result::Ok, now);
    }
    break;
  case Type::AvatarData:
    // El avatar solo empieza después de mi ACK: si llega, el ACK se perdió
    // pero A ya tiene mi estampa. Sin esto, la espera de B se alarga con
    // cada trama de A (el canal está ocupado) y no termina hasta que A calla.
    // ir_link la vuelve a entregar a la fase del avatar al arrancarla.
    if (frame.length >= IDS_BYTES && matches(frame.payload) && !initiator_ &&
        haveCard_) {
      peer_.confirmed = true;
      finish(Result::Ok, now);
    }
    break;
  case Type::Nack:
    if (frame.length >= IDS_BYTES && matches(frame.payload)) {
      finish(Result::Rejected, now);
    }
    break;
  default:
    break; // PING y los tipos de otras fases no son de la sesión
  }
}

void Session::onTxDone(uint32_t now) {
  txInFlight_ = false;
  if (finishAfterTx_ != Result::None) {
    finish(finishAfterTx_, now);
  } else if (state_ == State::Searching ||
             (state_ == State::Exchanging && initiator_)) {
    wait(now, cfg::ir::REPLY_MS);
  } else if (state_ == State::Exchanging) {
    wait(now, cfg::ir::LINGER_MS); // Por si el otro repite
  }
}

void Session::tick(uint32_t now, bool channelBusy) {
  if (txInFlight_) {
    return;
  }
  if (state_ == State::Searching && reached(now, searchUntil_)) {
    finish(Result::NotFound, now);
    return;
  }
  if (state_ == State::Exchanging && reached(now, sessionUntil_)) {
    finish(haveCard_ ? Result::Ok : Result::Timeout, now);
    return;
  }
  if (!waiting_) {
    return;
  }
  if (channelBusy) {
    // Llega una trama: la espera vuelve a contar desde que termine. Si llega
    // corrupta, el otro la repetirá dentro de la misma espera.
    if (!reached(deadline_, now + waitMs_)) {
      deadline_ = now + waitMs_;
    }
  } else if (reached(now, deadline_)) {
    onWaitExpired(now);
  }
}

const Frame *Session::outbox(uint32_t now, bool channelBusy) {
  if (!outPending_ || txInFlight_ || !reached(now, outReadyAt_)) {
    return nullptr;
  }
  if (channelBusy) {
    if (outDropIfBusy_) {
      outPending_ = false;
      wait(now, cfg::ir::LINGER_MS); // Si el otro repite, se contesta
    }
    return nullptr;
  }
  return &out_;
}

void Session::taken(uint32_t now) {
  outPending_ = false;
  txInFlight_ = true;
  waiting_ = false;
  if (state_ == State::Searching) {
    helloAt_ = now;
  }
}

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

// --- Privadas ----------------------------------------------------------------
uint16_t Session::randomId() {
  uint16_t id = 0;
  while (id == 0) {
    id = static_cast<uint16_t>(random_());
  }
  return id;
}

uint32_t Session::backoff() {
  return cfg::ir::BACKOFF_MIN_MS +
         random_() % (cfg::ir::BACKOFF_MAX_MS - cfg::ir::BACKOFF_MIN_MS + 1);
}

void Session::setState(State state) {
  if (state != state_) {
    state_ = state;
    changed_ = true;
  }
}

void Session::finish(Result result, uint32_t now) {
  result_ = result;
  duration_ = now - startedAt_;
  outPending_ = false;
  waiting_ = false;
  finishAfterTx_ = Result::None;
  finished_ = true;
  changed_ = true;
  setState(listening_ ? State::Listening : State::Idle);
}

void Session::wait(uint32_t now, uint32_t ms) {
  waiting_ = true;
  waitMs_ = ms;
  deadline_ = now + ms;
}

// Vuelve a mandar out_ tal cual (mismo seq): una repetición.
void Session::send(uint32_t readyAt, bool dropIfBusy) {
  outPending_ = true;
  outReadyAt_ = readyAt;
  outDropIfBusy_ = dropIfBusy;
  waiting_ = false;
}

void Session::queueHello(uint32_t readyAt, bool reply) {
  out_.type = Type::Hello;
  out_.seq = ++seq_;
  out_.length = HELLO_BYTES;
  put16(out_.payload, sid_);
  put16(out_.payload + 2, reply ? rid_ : 0);
  put16(out_.payload + 4, mine_->badgeNo);
  put32(out_.payload + 6, nonce_);
  if (caps_ != 0) {
    out_.length = HELLO_AVATAR_BYTES;
    out_.payload[HELLO_BYTES] = caps_;
    put16(out_.payload + HELLO_BYTES + 1, avatarCrc_);
  }
  send(readyAt, reply);
}

void Session::queueCard(uint32_t now) {
  out_.type = Type::Card;
  out_.seq = ++seq_;
  out_.length = CARD_BYTES;
  if (share_ != nullptr) {
    memcpy(out_.payload + CARD_BYTES, share_, SHARE_BYTES);
    out_.length += SHARE_BYTES;
  }
  put16(out_.payload, sid_);
  put16(out_.payload + 2, rid_);
  memcpy(out_.payload + IDS_BYTES, mine_, sizeof(card::Card));
  uint8_t *const token = out_.payload + IDS_BYTES + sizeof(card::Card);
  if (token_ != nullptr) {
    token_(peer_.badgeNo, peer_.nonce, token);
  } else {
    memset(token, 0, TOKEN_BYTES);
  }
  send(now, false);
}

void Session::queueShort(Type type, uint8_t reason, uint32_t now) {
  out_.type = type;
  out_.seq = ++seq_;
  out_.length = type == Type::Nack ? IDS_BYTES + 1 : IDS_BYTES;
  put16(out_.payload, sid_);
  put16(out_.payload + 2, rid_);
  out_.payload[IDS_BYTES] = reason;
  send(now, false);
}

bool Session::matches(const uint8_t *p) const {
  return state_ == State::Exchanging && get16(p) == sid_ &&
         get16(p + 2) == rid_;
}

void Session::onHello(const uint8_t *p, size_t length, uint32_t now) {
  const uint16_t sid = get16(p);
  const uint16_t rid = get16(p + 2);
  const uint16_t badgeNo = get16(p + 4);
  const uint32_t nonce = get32(p + 6);
  const bool offer = length >= HELLO_AVATAR_BYTES;
  const uint8_t caps = offer ? p[HELLO_BYTES] : 0;
  const uint16_t avatarCrc = offer ? get16(p + HELLO_BYTES + 1) : 0;

  if (rid != 0) {
    // Respuesta: solo si es a mi búsqueda (la primera que llega).
    if (state_ == State::Searching && initiator_ && sid == sid_) {
      rid_ = rid;
      peer_.badgeNo = badgeNo;
      peer_.nonce = nonce;
      peer_.caps = caps;
      peer_.avatarCrc = avatarCrc;
      retries_ = 0;
      startedAt_ = helloAt_;
      sessionUntil_ = now + cfg::ir::SESSION_MS;
      setState(State::Exchanging);
      queueCard(now);
    }
    return;
  }

  const uint32_t jitter = random_() % (cfg::ir::ANSWER_JITTER_MS + 1);
  if (state_ == State::Exchanging && !initiator_ && sid == sid_) {
    // El otro no oyó mi respuesta: se repite (si aún no llegó su estampa).
    if (!haveCard_) {
      send(now + jitter, true);
    }
    return;
  }
  // Petición nueva. Si yo también busco, contesta el de sid mayor.
  const bool answer =
      state_ == State::Listening || (state_ == State::Searching && sid < sid_);
  if (!answer) {
    return;
  }
  initiator_ = false;
  sid_ = sid;
  rid_ = randomId();
  nonce_ = random_();
  haveCard_ = false;
  peer_ = {};
  peer_.badgeNo = badgeNo;
  peer_.nonce = nonce;
  peer_.caps = caps;
  peer_.avatarCrc = avatarCrc;
  result_ = Result::None;
  finishAfterTx_ = Result::None;
  startedAt_ = now;
  sessionUntil_ = now + cfg::ir::SESSION_MS;
  setState(State::Exchanging);
  queueHello(now + jitter, true);
}

void Session::onCard(const uint8_t *p, size_t length, uint32_t now) {
  card::Card received;
  memcpy(&received, p + IDS_BYTES, sizeof(received));
  // La firma y el token no se pueden verificar aquí (son de su clave): los
  // verifica tools/verify_album.py con lo que guarda el álbum.
  if (received.version != card::VERSION || received.badgeNo != peer_.badgeNo) {
    queueShort(Type::Nack, BAD_CARD, now);
    finishAfterTx_ = Result::Rejected;
    return;
  }
  const bool duplicate = haveCard_;
  if (!duplicate) {
    peer_.card = received;
    memcpy(peer_.token, p + IDS_BYTES + sizeof(card::Card), TOKEN_BYTES);
    peer_.localNonce = nonce_;
    peer_.hasShare = length >= CARD_BYTES + SHARE_BYTES;
    if (peer_.hasShare) {
      memcpy(peer_.share, p + CARD_BYTES, SHARE_BYTES);
    }
    haveCard_ = true;
  }
  if (initiator_) {
    peer_.confirmed = true; // Su CARD es el ACK de la mía
    queueShort(Type::Ack, 0, now);
    finishAfterTx_ = Result::Ok;
  } else if (duplicate) {
    send(now, false); // No le llegó mi estampa: out_ sigue siendo esa
  } else {
    queueCard(now);
  }
}

void Session::onWaitExpired(uint32_t now) {
  waiting_ = false;
  if (state_ == State::Searching) {
    send(now + backoff(), false); // Otro HELLO (mismo sid)
  } else if (state_ != State::Exchanging) {
    // Nada que esperar.
  } else if (!initiator_) {
    finish(haveCard_ ? Result::Ok : Result::Timeout, now);
  } else if (retries_ < cfg::ir::RETRIES) {
    ++retries_;
    send(now + backoff(), false); // Mi estampa otra vez
  } else {
    finish(Result::Timeout, now);
  }
}

} // namespace ir_session
