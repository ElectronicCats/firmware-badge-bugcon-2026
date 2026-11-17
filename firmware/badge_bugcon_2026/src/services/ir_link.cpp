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
#include "villa_tour.h"

namespace ir_link {

static_assert(ECHO_NO < cfg::villa::MASTER_FIRST ||
                  ECHO_NO > villa_tour::MASTER_LAST,
              "el Eco no puede tener dorsal de maestro de villa");

namespace {

constexpr const char *TAG = "ir_link";

using ir_session::Result;
using ir_session::Session;
using ir_session::State;

// Quién transmite: de qué sesión salió la trama en curso (para el lazo:
// cada quien oye al que no mandó) o la consola (PING suelto, sin sesión).
enum class Origin : uint8_t {
  Console,
  CardMine,
  CardEcho,
  CupMine,
  CupEcho,
  Held
};

Session mine;
Session echo;             // Par virtual del lazo (setLoopback con echo)
card::Card echoCard = {}; // Su estampa
uint8_t echoKey[identity::KEY_BYTES];
uint16_t echoNo_ = ECHO_NO;
// Tiro falso de Eco: x = su dorsal (little endian), y en 0xEC.
uint8_t echoShare[ir_session::SHARE_BYTES];
bool echoActive = false;

// Copa por IR: mi sesión y, con el lazo, un segundo par virtual.
cup_link::Session cup_;
cup_link::Session cupEcho_;
cup::Squad cupEchoSquad_ = {};
cup_link::Session::Names cupEchoNames_ = {};
bool cupEchoActive_ = false;
bool cupEchoThinking_ = false;
uint32_t cupEchoThinkUntil_ = 0;

bool isCupFrameType(ir_frame::Type type) {
  return type == ir_frame::Type::CupHello || type == ir_frame::Type::CupData ||
         type == ir_frame::Type::CupAck;
}

ir_frame::Timing timing_ = ir_frame::DEFAULT_TIMING;
uint16_t rxDurations[cfg::ir::MAX_PULSES];
uint16_t txDurations[ir_frame::MAX_DURATIONS];
ir_frame::Frame rxFrame;

bool loopback_ = false;
bool transmitting_ = false;
uint32_t quietUntil = 0; // cfg::ir::TX_GAP_MS tras cada transmisión
Origin txFrom = Origin::Console;
// Con el lazo, de quién es la última trama que terminó de salir. La trama
// que el RX entrega es la de txFrom si su IrTxDone aún no se procesa (con el
// loop atrasado, ir_rx la publica antes en la misma vuelta del scheduler) y
// la de heardFrom si ya: la siguiente no sale hasta leerla (busy() del RX) y
// TX_GAP_MS después. Sin esto, una sesión se oía a sí misma.
Origin heardFrom = Origin::Console;
bool restoreCarrier = false; // Tras un código de TV, la del enlace
uint32_t linkCarrier = 0;
bool portActive_ = false;
uint32_t portUntil = 0;
// Botón sostenido (startHeld): la repetición vive en el búfer de quien llama.
struct Held {
  const uint16_t *repeat;
  size_t length;
  uint32_t silenceUs; // Al final de cada repetición
  uint32_t untilMs;   // cfg::ir::HOLD_MAX_MS
  bool active;        // En el aire
  bool stopping;      // Ya lo soltaron: termina la que está en el aire
};
Held held = {};
uint32_t codeQuietUntil = 0; // cfg::ir::CODE_GAP_MS tras un botón
Observer observer_ = nullptr;
Stats counters = {};

uint32_t randomWord() { return esp_random(); }

void echoToken(uint16_t to, uint32_t nonce, uint8_t *out) {
  identity::tokenWith(echoKey, echoNo_, to, nonce, out);
}

bool reached(uint32_t now, uint32_t at) {
  return static_cast<int32_t>(now - at) >= 0;
}

bool startTx(const uint16_t *durations, size_t length, Origin from,
             uint32_t trailingUs = 0) {
  if (transmitting_) {
    return false;
  }
  if (!loopback_) {
    ir_receiver::setEnabled(false); // Sin eco propio
  }
  const uint32_t begin = micros();
  if (!ir_transmitter::send(durations, length, trailingUs)) {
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

bool transmit(const ir_frame::Frame &frame, Origin from) {
  const size_t length =
      ir_frame::encode(frame, timing_, txDurations, ir_frame::MAX_DURATIONS);
  return length > 0 && startTx(txDurations, length, from);
}

// Una búsqueda o un intercambio (estampa o Copa) no deben quedarse a medias
// por el sueño. Un solo bit para las dos sesiones: es el mismo radio.
bool inProgress(State s) {
  return s == State::Searching || s == State::Exchanging;
}
void updateIrHold() {
  // El maestro de villa escucha todo el evento: nunca duerme.
  if (inProgress(mine.state()) || inProgress(cup_.state()) || held.active ||
      villa_tour::isMaster(identity::badgeNo())) {
    power::holdAwake(power::Hold::Ir);
  } else {
    power::release(power::Hold::Ir);
  }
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
  updateIrHold();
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

// Igual que notify(), para la sesión de la Copa: su propio evento.
void notifyCup(bool force) {
  const bool changed = cup_.takeChanged();
  const bool finished = cup_.takeFinished();
  if (cupEchoActive_) {
    cupEcho_.takeChanged();
    cupEcho_.takeFinished();
  }
  if (!changed && !finished && !force) {
    return;
  }
  updateIrHold();
  cup_link::Result result = cup_link::Result::None;
  if (finished) {
    result = cup_.result();
    LOG_I(TAG, "copa por ir %s", ir_session::resultName(result));
  }
  event_bus::publish(EventType::CupLinkChanged,
                     static_cast<uint8_t>(cup_.state()),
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
  const bool cupFrame = isCupFrameType(rxFrame.type);
  const Origin from = transmitting_ ? txFrom : heardFrom;
  if (!loopback_) {
    cupFrame ? cup_.onFrame(rxFrame, now) : mine.onFrame(rxFrame, now);
  } else if (from == Origin::CardMine && echoActive) {
    echo.onFrame(rxFrame, now); // En el lazo cada quien oye al otro
  } else if (from == Origin::CardEcho) {
    mine.onFrame(rxFrame, now);
  } else if (from == Origin::CupMine && cupEchoActive_) {
    cupEcho_.onFrame(rxFrame, now);
  } else if (from == Origin::CupEcho) {
    cup_.onFrame(rxFrame, now);
  }
  notify(false);
  notifyCup(false);
}

void onTxDone(const Event &event, void *) {
  if (!transmitting_) {
    return;
  }
  transmitting_ = false;
  counters.lastAirtimeMs = event.value;
  const uint32_t now = millis();
  if (txFrom == Origin::Held && held.active) {
    // Sostenido: la siguiente sale ya, con la misma portadora y el RX apagado.
    const bool expired = reached(now, held.untilMs);
    if (!held.stopping && !expired &&
        startTx(held.repeat, held.length, Origin::Held, held.silenceUs)) {
      return;
    }
    if (expired && !held.stopping) {
      LOG_W(TAG, "botón sostenido: tope de %lu ms",
            static_cast<unsigned long>(cfg::ir::HOLD_MAX_MS));
    }
    held.active = false;
    codeQuietUntil = now + cfg::ir::CODE_GAP_MS;
    updateIrHold();
  }
  ir_receiver::setEnabled(true);
  if (restoreCarrier) {
    restoreCarrier = false;
    ir_transmitter::setCarrier(linkCarrier, cfg::ir::CARRIER_DUTY);
  }
  heardFrom = txFrom;
  quietUntil = now + cfg::ir::TX_GAP_MS;
  switch (txFrom) {
  case Origin::CardMine:
    mine.onTxDone(now);
    break;
  case Origin::CardEcho:
    echo.onTxDone(now);
    break;
  case Origin::CupMine:
    cup_.onTxDone(now);
    break;
  case Origin::CupEcho:
    cupEcho_.onTxDone(now);
    break;
  default:
    break;
  }
  notify(false);
  notifyCup(false);
}

// Eco de la Copa (con el lazo): piensa un rato y somete una táctica al azar,
// como si fuera otro jugador. Solo avanza cuando a la sesión le toca.
void updateCupEcho(uint32_t now) {
  if (cupEchoActive_ && cupEcho_.state() == State::Idle) {
    cupEcho_.setListening(true, now); // Escucha de un partido: otra vez
  }
  cup::Tactic side0, side1; // El Eco no simula el partido: solo lo avanza
  cupEcho_.takePlay(side0, side1, now);
  if (!cupEchoActive_ || !cupEcho_.needTactic()) {
    cupEchoThinking_ = false;
    return;
  }
  if (!cupEchoThinking_) {
    cupEchoThinking_ = true;
    cupEchoThinkUntil_ = now + 300 + randomWord() % 700;
  } else if (reached(now, cupEchoThinkUntil_)) {
    cupEcho_.submitTactic(
        static_cast<cup::Tactic>(randomWord() % cup::TACTIC_COUNT), now);
    cupEchoThinking_ = false;
  }
}

} // namespace

void setEchoNo(uint16_t badgeNo) {
  echoNo_ = badgeNo;
  echoCard.badgeNo = badgeNo;
  identity::devKey(badgeNo, echoKey);
  identity::cardSig(echoKey, &echoCard, echoCard.sig);
  memset(echoShare, 0xEC, sizeof(echoShare));
  echoShare[0] = badgeNo & 0xFF;
  echoShare[1] = badgeNo >> 8;
  echo.setShare(echoShare);
}

uint16_t echoNo() { return echoNo_; }

bool init() {
  mine.begin(&card::get(), randomWord, identity::token);
  echoCard.version = card::VERSION;
  echoCard.type = card::ATTENDEE;
  strncpy(echoCard.nickname, "Eco", sizeof(echoCard.nickname));
  echoCard.team = 0;
  echoCard.position = 0;
  setEchoNo(ECHO_NO);
  echo.begin(&echoCard, randomWord, echoToken);
  // Eco Copa: plantilla pareja, sin editar (como la de un asistente
  // que no tocó sus estadísticas), con nombres genéricos.
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    cupEchoSquad_.players[i].position = i;
    snprintf(cupEchoNames_[i], sizeof(cupEchoNames_[i]), "Eco %u", i + 1);
  }
  cupEcho_.begin(ECHO_NO, cupEchoSquad_, cupEchoNames_, randomWord);
  return event_bus::subscribe(EventType::IrFrameReceived, onFrame) &&
         event_bus::subscribe(EventType::IrTxDone, onTxDone);
}

void update() {
  const uint32_t now = millis();
  if (villa_tour::isMaster(identity::badgeNo())) {
    // Maestro de villa: la recepción no vence ni se apaga.
    if (!portActive_) {
      setPort(true);
    } else if (reached(now, portUntil)) {
      portUntil = now + cfg::ir::PORT_ACTIVE_MS;
    }
  } else if (portActive_ && reached(now, portUntil)) {
    setPort(false);
  }
  const bool busy = ir_receiver::busy();
  mine.tick(now, busy);
  if (echoActive) {
    echo.tick(now, busy);
  }
  cup_.tick(now, busy);
  if (cupEchoActive_) {
    cupEcho_.tick(now, busy);
  }
  updateCupEcho(now);
  if (!transmitting_ && !ir_transmitter::busy() && reached(now, quietUntil)) {
    const ir_frame::Frame *frame = mine.outbox(now, busy);
    if (frame != nullptr && transmit(*frame, Origin::CardMine)) {
      mine.taken(now);
    } else if (echoActive && (frame = echo.outbox(now, busy)) != nullptr &&
               transmit(*frame, Origin::CardEcho)) {
      echo.taken(now);
    } else if ((frame = cup_.outbox(now, busy)) != nullptr &&
               transmit(*frame, Origin::CupMine)) {
      cup_.taken(now);
    } else if (cupEchoActive_ &&
               (frame = cupEcho_.outbox(now, busy)) != nullptr &&
               transmit(*frame, Origin::CupEcho)) {
      cupEcho_.taken(now);
    }
  }
  notify(false);
  notifyCup(false);
}

// Sin nickname propio la estampa no sale por IR (ni enviar ni contestar);
// los maestros de villa se provisionan con el suyo y no se bloquean.
static bool canShare() {
  return !card::defaultNickname() || villa_tour::isMaster(identity::badgeNo());
}

void setPort(bool active) {
  if (active && !canShare()) {
    LOG_W(TAG, "sin nickname propio: puerto IR bloqueado");
    return;
  }
  portActive_ = active;
  portUntil = millis() + cfg::ir::PORT_ACTIVE_MS;
  mine.setListening(active, millis());
  LOG_I(TAG, "puerto IR %s", active ? "activo" : "inactivo");
  notify(true); // Aunque no cambie el estado, cambia el icono
}

bool portActive() { return portActive_; }

uint32_t portRemainingMs() { return portActive_ ? portUntil - millis() : 0; }

bool startExchange() {
  if (!canShare()) {
    LOG_W(TAG, "sin nickname propio: no se envía la estampa");
    return false;
  }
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
  return !ir_transmitter::busy() && transmit(frame, Origin::Console);
}

bool sendRaw(const uint16_t *durationsUs, size_t length) {
  return !ir_transmitter::busy() &&
         startTx(durationsUs, length, Origin::Console);
}

namespace {
bool startCode(const uint16_t *durationsUs, size_t length, uint32_t carrierHz,
               Origin from, uint32_t trailingUs) {
  const uint32_t link = ir_transmitter::carrier();
  if (transmitting_ || ir_transmitter::busy() ||
      !ir_transmitter::setCarrier(link == 0 ? 0 : carrierHz,
                                  cfg::ir::TV_CARRIER_DUTY)) {
    return false;
  }
  if (!startTx(durationsUs, length, from, trailingUs)) {
    ir_transmitter::setCarrier(link, cfg::ir::CARRIER_DUTY);
    return false;
  }
  restoreCarrier = true;
  linkCarrier = link;
  return true;
}
} // namespace

bool sendCode(const uint16_t *durationsUs, size_t length, uint32_t carrierHz) {
  return startCode(durationsUs, length, carrierHz, Origin::Console, 0);
}

bool startHeld(const uint16_t *press, size_t pressLength,
               const uint16_t *repeat, const ir_protocol::Repeat &timing,
               uint32_t carrierHz) {
  if (held.active || !reached(millis(), codeQuietUntil) ||
      !startCode(press, pressLength, carrierHz, Origin::Held,
                 timing.length > 0 ? timing.afterPressUs : 0)) {
    return false;
  }
  held = {repeat,
          timing.length,
          timing.afterRepeatUs,
          millis() + cfg::ir::HOLD_MAX_MS,
          true,
          timing.length == 0};
  updateIrHold();
  return true;
}

void stopHeld() { held.stopping = true; }

bool heldActive() { return held.active; }

bool transmitting() { return transmitting_; }

void setLoopback(bool on, bool withEcho) {
  loopback_ = on;
  echoActive = on && withEcho;
  cupEchoActive_ = on && withEcho;
  if (echoActive) {
    echo.setListening(true, millis());
  } else {
    echo.cancel(millis());
  }
  if (cupEchoActive_) {
    cupEcho_.setListening(true, millis());
  } else {
    cupEcho_.cancel(millis());
  }
  ir_receiver::setEnabled(true);
}

bool loopback() { return loopback_; }

bool echoSearch() { return echoActive && echo.search(millis()); }

const ir_session::Peer &echoPeer() { return echo.peer(); }

// --- Copa por IR ------------------------------------------------------
void cupBegin(uint16_t myBadgeNo, const cup::Squad &mine_squad,
              const cup_link::Session::Names &names) {
  cup_.begin(myBadgeNo, mine_squad, names, randomWord);
}

bool cupSearch() {
  const bool started = cup_.search(millis());
  notifyCup(false);
  return started;
}

void cupSetListening(bool on) {
  cup_.setListening(on, millis(), cfg::cup_link::SEARCH_MS);
  notifyCup(true);
}

void cupCancel() {
  cup_.cancel(millis());
  notifyCup(false);
}

cup_link::Session &cupSession() { return cup_; }
cup_link::Session &cupEchoSession() { return cupEcho_; }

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
