/**
 * @file cup_link.h
 * @brief Copa BugCon por IR (F7.5, §5.2 sesión 63): intercambia las dos
 * plantillas de 5 estampas y acuerda una semilla común por commit-reveal
 * entre dos badges, para que games/cup.h simule el mismo partido en ambos.
 *
 *   A (busca)                                  B (puerto activo)
 *   CUPHELLO(sid, 0, A.no, nonce_A)     ───►
 *                                       ◄───   CUPHELLO(sid, rid, B.no, n_B)
 *   CUPDATA(sid, rid, Squad0, mis 3)    ───►
 *                                       ◄───   CUPDATA(sid, rid, Squad0, ...)
 *   CUPACK(sid, rid, Squad0, 0)         ◄──►
 *   ... Squad1 (los 2 restantes), SeedCommit, SeedReveal, Tactic × jugada ...
 *
 * - Lado 0 = el badge de dorsal menor (desempate por nonce si son iguales,
 *   caso solo de desarrollo sin provisionar): ambos construyen
 *   `cup::Match` con `match.start(squadOf(0), squadOf(1), seed)` en el mismo
 *   orden, así el resultado es idéntico en los dos badges.
 * - Semilla: cada lado manda un commit = scramble(mi número al azar) y, tras
 *   tener el del otro, lo revela; ninguno puede escoger su número después de
 *   ver el ajeno. `seed = número_A ^ número_B`. El scramble (cup_link.cpp)
 *   no es criptográfico (basta para que no se vea a simple vista): alcanza
 *   para un juego de feria, no para competir por premio. ponytail: si el
 *   reto N3 o algún premio llegara a depender de la Copa por IR, cambiar a
 *   HMAC-SHA256 como services/identity.
 * - Cada paso (saludo, 2 de plantilla, 2 de semilla y 1 por jugada) es un
 *   CUPDATA contestado con CUPACK; quien no recibe su ACK reenvía, como la
 *   CARD de ir_session. Tras el saludo los dos lados son pares simétricos:
 *   no hay quien "busca" ni quien "contesta" (cada quien reenvía lo suyo
 *   hasta que le llega el ACK, y contesta lo del otro apenas lo recibe). La
 *   táctica de una jugada espera a que la app la someta (el jugador piensa
 *   su turno): el reloj de espera no corre mientras la mía no ha salido.
 * - Lógica pura: no transmite ni lee el reloj (como ir_session). La prueba
 *   de 1000 semillas (tools/test_game_engine.py) simula dos sesiones con un
 *   canal con pérdidas, en la PC.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../games/cup.h"
#include "card.h"
#include "ir_frame.h"
#include "ir_session.h"

namespace cup_link {

// Reutilizados: mismos nombres y significado que ir_session.
using ir_session::Result;
using ir_session::State;

constexpr size_t NAME_BYTES = card::NICK_BYTES; // Sin NUL, como la estampa

class Session {
public:
  using Random = uint32_t (*)();
  /** nombres[i] = nickname del jugador del lugar i (sin NUL obligatorio). */
  using Names = char[cup::SQUAD][NAME_BYTES];

  /**
   * `mine`/`names` deben vivir mientras dure la búsqueda o el intercambio
   * (como ir_session): se copian a squad_/names_ en cuanto se resuelve el
   * lado, nada más empezar (primer HELLO contestado).
   */
  void begin(uint16_t myBadgeNo, const cup::Squad &mine, const Names &names,
             Random random);

  /**
   * Espera a quien busque y contesta al primero (un partido es de dos: al
   * empezar un intercambio deja de escuchar). forMs = 0 sin límite (el eco
   * del lazo); si no, a los forMs termina con Result::NotFound.
   */
  void setListening(bool on, uint32_t now, uint32_t forMs = 0);
  bool listening() const { return listening_; }
  /** Empieza a buscar; false si ya hay una búsqueda o un intercambio. */
  bool search(uint32_t now);
  void cancel(uint32_t now);

  void onFrame(const ir_frame::Frame &frame, uint32_t now);
  void onTxDone(uint32_t now);
  void tick(uint32_t now, bool channelBusy);
  /** Trama lista para transmitir (nullptr si no hay o no toca aún). */
  const ir_frame::Frame *outbox(uint32_t now, bool channelBusy);
  void taken(uint32_t now);

  State state() const { return state_; }
  Result result() const { return result_; }
  /** true una vez tras cada cambio de estado. */
  bool takeChanged();
  /** true una vez al terminar (resultado válido en result()). */
  bool takeFinished();

  /** Ya se conocen ambas plantillas y la semilla: el partido puede armarse. */
  bool ready() const { return step_ > Step::SeedReveal; }
  /** Lado de este badge: 0 (dorsal menor) o 1. Válido con ready(). */
  uint8_t mySide() const { return mySide_; }
  uint16_t peerBadgeNo() const { return peerBadgeNo_; }
  const cup::Squad &squadOf(uint8_t side) const { return squad_[side & 1]; }
  /** Nickname del jugador `player` del lado `side`, con NUL. */
  const char *nameOf(uint8_t side, uint8_t player) const {
    return names_[side & 1][player];
  }
  uint32_t seed() const { return seed_; }

  /** Toca someter mi táctica de la jugada en curso (aún no lo hice). */
  bool needTactic() const {
    return step_ == Step::Tactic && !haveMyTactic_;
  }
  uint8_t playIndex() const { return playIndex_; }
  /** El jugador eligió; sin efecto si ya se sometió la de esta jugada. */
  void submitTactic(cup::Tactic tactic, uint32_t now);
  /**
   * Ya hay táctica de los dos lados para playIndex(): entrega las dos
   * (ordenadas por lado, listas para cup::Match::play()) y pasa a la
   * siguiente jugada (o termina, tras la última). true una sola vez por
   * jugada.
   */
  bool takePlay(cup::Tactic &side0, cup::Tactic &side1, uint32_t now);

private:
  enum class Step : uint8_t {
    Hello,
    Squad0,
    Squad1,
    SeedCommit,
    SeedReveal,
    Tactic,
    Done,
  };
  enum class Sent : uint8_t { None, Hello, Ack, Data };

  void setState(State state);
  void finish(Result result, uint32_t now);
  void progressed(uint32_t now) { lastProgressAt_ = now; }
  void resolveSide();
  void resetStepFlags();
  void buildHello(bool reply);
  void buildData(uint32_t now);
  void queueAck(Step step, uint8_t index);
  void onHello(const uint8_t *p, size_t length, uint32_t now);
  void onData(const uint8_t *p, size_t length, uint32_t now);
  void onAck(const uint8_t *p, size_t length, uint32_t now);
  bool sidMatches(const uint8_t *p) const;
  void advance(uint32_t now);
  uint16_t randomId();
  uint8_t peerSide() const { return static_cast<uint8_t>(1 - mySide_); }
  static uint8_t wireKind(Step s) {
    return static_cast<uint8_t>(s) - static_cast<uint8_t>(Step::Squad0);
  }
  static Step stepOfWireKind(uint8_t k) {
    return static_cast<Step>(k + static_cast<uint8_t>(Step::Squad0));
  }

  uint16_t myBadgeNo_ = 0;
  const cup::Squad *mine_ = nullptr;
  const Names *mineNames_ = nullptr;
  Random random_ = nullptr;

  State state_ = State::Idle;
  Result result_ = Result::None;
  bool listening_ = false;
  bool changed_ = false;
  bool finished_ = false;
  uint16_t sid_ = 0;
  uint16_t rid_ = 0;
  uint32_t nonce_ = 0;
  uint32_t searchUntil_ = 0;
  bool listenTimed_ = false;
  uint32_t listenUntil_ = 0;
  uint32_t lastProgressAt_ = 0;

  Step step_ = Step::Hello;
  uint16_t peerBadgeNo_ = 0;
  uint32_t peerNonce_ = 0;
  uint8_t mySide_ = 0;
  cup::Squad squad_[2] = {};
  char names_[2][cup::SQUAD][NAME_BYTES + 1] = {};
  uint32_t mySeedPart_ = 0;
  uint32_t peerSeedCommit_ = 0;
  uint32_t peerSeedPart_ = 0;
  uint32_t seed_ = 0;

  uint8_t playIndex_ = 0;
  cup::Tactic myTactic_ = cup::ATTACK;
  cup::Tactic peerTactic_ = cup::ATTACK;
  bool haveMyTactic_ = false;
  bool havePeerTactic_ = false;
  bool playReady_ = false;

  // Un paso: mi dato (reenviado hasta el ACK) y el ACK que le debo al otro.
  bool haveLocalData_ = false;
  bool myDataAcked_ = false;
  bool peerDataSeen_ = false;
  ir_frame::Frame outData_ = {};
  uint32_t outDataAt_ = 0;
  bool ackPending_ = false;
  ir_frame::Frame outAck_ = {};

  bool helloReplyPending_ = false;
  uint32_t nextHelloAt_ = 0;
  ir_frame::Frame outHello_ = {};

  Sent lastOffered_ = Sent::None;
  bool txInFlight_ = false;
};

} // namespace cup_link
