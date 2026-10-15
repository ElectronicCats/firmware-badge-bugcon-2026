/**
 * @file ir_link.cpp
 * @brief Implementación del enlace BugBeam.
 */
#include "ir_link.h"

#include <Arduino.h>
#include <esp_random.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/ir_receiver.h"
#include "../peripherals/ir_transmitter.h"
#include "../utils/log.h"
#include "card.h"
#include "identity.h"
#include "power.h"

namespace ir_link {
namespace {

constexpr const char *TAG = "ir_link";

using ir_session::Result;
using ir_session::Session;
using ir_session::State;

// Quién transmite: la sesión de este badge, el par virtual o la consola.
enum Sender : int8_t { CONSOLE = -1, MINE = 0, ECHO = 1 };

Session mine;
Session echo;             // Par virtual del lazo (setLoopback con echo)
card::Card echoCard = {}; // Su estampa
uint8_t echoKey[identity::KEY_BYTES];
// Tiro falso de Eco: x = ECHO_NO (little endian), y en 0xEC.
const uint8_t ECHO_SHARE[ir_session::SHARE_BYTES] = {
    ECHO_NO & 0xFF, ECHO_NO >> 8, 0xEC, 0xEC, 0xEC, 0xEC, 0xEC, 0xEC, 0xEC,
    0xEC,           0xEC,         0xEC, 0xEC, 0xEC, 0xEC, 0xEC, 0xEC, 0xEC};
bool echoActive = false;

ir_frame::Timing timing_ = ir_frame::DEFAULT_TIMING;
uint16_t rxDurations[cfg::ir::MAX_PULSES];
uint16_t txDurations[ir_frame::MAX_DURATIONS];
ir_frame::Frame rxFrame;

bool loopback_ = false;
bool transmitting_ = false;
Sender txFrom = CONSOLE;
bool restoreCarrier = false; // Tras un código de TV, la del enlace
uint32_t linkCarrier = 0;
bool portActive_ = false;
uint32_t portUntil = 0;
Observer observer_ = nullptr;
Stats counters = {};

uint32_t randomWord() { return esp_random(); }

void echoToken(uint16_t to, uint32_t nonce, uint8_t *out) {
  identity::tokenWith(echoKey, ECHO_NO, to, nonce, out);
}

bool reached(uint32_t now, uint32_t at) {
  return static_cast<int32_t>(now - at) >= 0;
}

bool startTx(const uint16_t *durations, size_t length, Sender from) {
  if (transmitting_) {
    return false;
  }
  if (!loopback_) {
    ir_receiver::setEnabled(false); // Sin eco propio
  }
  const uint32_t begin = micros();
  if (!ir_transmitter::send(durations, length)) {
    ir_receiver::setEnabled(true);
    return false;
  }
  counters.maxSendUs =
      max(counters.maxSendUs, static_cast<uint32_t>(micros() - begin));
  ++counters.framesTx;
  transmitting_ = true;
  txFrom = from;
  return true;
}

bool transmit(const ir_frame::Frame &frame, Sender from) {
  const size_t length =
      ir_frame::encode(frame, timing_, txDurations, ir_frame::MAX_DURATIONS);
  return length > 0 && startTx(txDurations, length, from);
}

// Publica el cambio de estado de mi sesión (el par virtual no publica).
void notify(bool force) {
  const bool changed = mine.takeChanged();
  const bool finished = mine.takeFinished();
  if (echoActive) {
    echo.takeChanged();
    echo.takeFinished();
  }
  if (!changed && !finished && !force) {
    return;
  }
  // Una búsqueda o un intercambio no deben quedarse a medias por el sueño.
  if (mine.state() == State::Searching || mine.state() == State::Exchanging) {
    power::holdAwake(power::Hold::Ir);
  } else {
    power::release(power::Hold::Ir);
  }
  Result result = Result::None;
  if (finished) {
    result = mine.result();
    if (result == Result::Ok) {
      ++counters.sessionsOk;
    } else if (result != Result::Cancelled) {
      ++counters.sessionsFailed;
    }
    LOG_I(TAG, "intercambio %s en %lu ms (%s)", ir_session::resultName(result),
          static_cast<unsigned long>(mine.lastDurationMs()),
          mine.initiator() ? "busqué" : "contesté");
  }
  event_bus::publish(EventType::IrLinkChanged,
                     static_cast<uint8_t>(mine.state()),
                     static_cast<int32_t>(result));
}

void onFrame(const Event &, void *) {
  const size_t length =
      ir_receiver::readFrame(rxDurations, cfg::ir::MAX_PULSES);
  if (length == 0) {
    return;
  }
  ++counters.framesRx;
  const ir_frame::Status status =
      ir_frame::decode(rxDurations, length, timing_, rxFrame);
  switch (status) {
  case ir_frame::Status::Ok:
    ++counters.framesOk;
    break;
  case ir_frame::Status::BadCrc:
    ++counters.badCrc;
    break;
  case ir_frame::Status::BadLength:
    ++counters.badLength;
    break;
  default:
    ++counters.notBeam;
    break;
  }
  if (observer_ != nullptr) {
    observer_(rxDurations, length, status, rxFrame);
  }
  if (status != ir_frame::Status::Ok) {
    return;
  }
  const uint32_t now = millis();
  if (!loopback_) {
    mine.onFrame(rxFrame, now);
  } else if (txFrom == MINE && echoActive) {
    echo.onFrame(rxFrame, now); // En el lazo cada quien oye al otro
  } else if (txFrom == ECHO) {
    mine.onFrame(rxFrame, now);
  }
  notify(false);
}

void onTxDone(const Event &event, void *) {
  if (!transmitting_) {
    return;
  }
  transmitting_ = false;
  counters.lastAirtimeMs = event.value;
  ir_receiver::setEnabled(true);
  if (restoreCarrier) {
    restoreCarrier = false;
    ir_transmitter::setCarrier(linkCarrier, cfg::ir::CARRIER_DUTY);
  }
  const uint32_t now = millis();
  if (txFrom == MINE) {
    mine.onTxDone(now);
  } else if (txFrom == ECHO) {
    echo.onTxDone(now);
  }
  notify(false);
}

} // namespace

bool init() {
  mine.begin(&card::get(), randomWord, identity::token);
  echoCard.version = card::VERSION;
  echoCard.type = card::ATTENDEE;
  echoCard.badgeNo = ECHO_NO;
  strncpy(echoCard.nickname, "Eco", sizeof(echoCard.nickname));
  echoCard.team = 0;
  echoCard.position = 0;
  identity::devKey(ECHO_NO, echoKey);
  identity::cardSig(echoKey, &echoCard, echoCard.sig);
  echo.begin(&echoCard, randomWord, echoToken);
  echo.setShare(ECHO_SHARE);
  return event_bus::subscribe(EventType::IrFrameReceived, onFrame) &&
         event_bus::subscribe(EventType::IrTxDone, onTxDone);
}

void update() {
  const uint32_t now = millis();
  if (portActive_ && reached(now, portUntil)) {
    setPort(false);
  }
  const bool busy = ir_receiver::busy();
  mine.tick(now, busy);
  if (echoActive) {
    echo.tick(now, busy);
  }
  if (!transmitting_ && !ir_transmitter::busy()) {
    Session *const sessions[] = {&mine, echoActive ? &echo : nullptr};
    for (size_t i = 0; i < 2; ++i) {
      if (sessions[i] == nullptr) {
        continue;
      }
      const ir_frame::Frame *frame = sessions[i]->outbox(now, busy);
      if (frame != nullptr && transmit(*frame, static_cast<Sender>(i))) {
        sessions[i]->taken(now);
        break;
      }
    }
  }
  notify(false);
}

void setPort(bool active) {
  portActive_ = active;
  portUntil = millis() + cfg::ir::PORT_ACTIVE_MS;
  mine.setListening(active, millis());
  LOG_I(TAG, "puerto IR %s", active ? "activo" : "inactivo");
  notify(true); // Aunque no cambie el estado, cambia el icono
}

bool portActive() { return portActive_; }

uint32_t portRemainingMs() { return portActive_ ? portUntil - millis() : 0; }

bool startExchange() {
  const bool started = mine.search(millis());
  notify(false);
  return started;
}

void cancel() {
  mine.cancel(millis());
  notify(false);
}

State state() { return mine.state(); }
Result result() { return mine.result(); }
const ir_session::Peer &peer() { return mine.peer(); }

void setShare(const uint8_t *share) { mine.setShare(share); }
uint32_t lastExchangeMs() { return mine.lastDurationMs(); }

void setObserver(Observer value) { observer_ = value; }

Observer observer() { return observer_; }

bool sendFrame(const ir_frame::Frame &frame) {
  return !ir_transmitter::busy() && transmit(frame, CONSOLE);
}

bool sendRaw(const uint16_t *durationsUs, size_t length) {
  return !ir_transmitter::busy() && startTx(durationsUs, length, CONSOLE);
}

bool sendCode(const uint16_t *durationsUs, size_t length, uint32_t carrierHz) {
  const uint32_t link = ir_transmitter::carrier();
  if (transmitting_ || ir_transmitter::busy() ||
      !ir_transmitter::setCarrier(link == 0 ? 0 : carrierHz,
                                  cfg::ir::TV_CARRIER_DUTY)) {
    return false;
  }
  if (!startTx(durationsUs, length, CONSOLE)) {
    ir_transmitter::setCarrier(link, cfg::ir::CARRIER_DUTY);
    return false;
  }
  restoreCarrier = true;
  linkCarrier = link;
  return true;
}

bool transmitting() { return transmitting_; }

void setLoopback(bool on, bool withEcho) {
  loopback_ = on;
  echoActive = on && withEcho;
  if (echoActive) {
    echo.setListening(true, millis());
  } else {
    echo.cancel(millis());
  }
  ir_receiver::setEnabled(true);
}

bool loopback() { return loopback_; }

bool echoSearch() { return echoActive && echo.search(millis()); }

const ir_session::Peer &echoPeer() { return echo.peer(); }

bool setCarrier(uint32_t hz) {
  return ir_transmitter::setCarrier(hz, cfg::ir::CARRIER_DUTY);
}
uint32_t carrier() { return ir_transmitter::carrier(); }

bool setTiming(const ir_frame::Timing &timing) {
  if (!ir_frame::valid(timing)) {
    return false;
  }
  timing_ = timing;
  return true;
}

const ir_frame::Timing &timing() { return timing_; }

Stats stats() { return counters; }

} // namespace ir_link
