/**
 * @file ir_session.h
 * @brief Sesión de intercambio de estampas BugBeam: HELLO →
 * CARD ↔ CARD → ACK, half-duplex, con reintentos, timeout y cancelación.
 *
 *   A (busca)                              B (puerto activo)
 *   HELLO(sid, 0, A.no, nonce_A)    ───►
 *                                   ◄───   HELLO(sid, rid, B.no, nonce_B)
 *   CARD(sid, rid, A.card, tok)     ───►
 *                                   ◄───   CARD(sid, rid, B.card, tok)
 *   ACK(sid, rid)                   ───►
 *
 * - Solo quien busca (A) reintenta: repite su HELLO hasta cfg::ir::SEARCH_MS
 *   y su CARD hasta cfg::ir::RETRIES veces. B solo contesta (también las
 *   repeticiones), así los dos nunca reintentan a la vez y no chocan entre sí.
 *   La CARD de B es a la vez el ACK de la de A.
 * - sid (lo elige A) y rid (lo elige B) identifican la sesión: si varios
 *   puertos activos contestan el mismo HELLO, A sigue con el primero y los
 *   demás ignoran las tramas con otro rid.
 * - Si dos badges buscan a la vez (modo rápido A+B en ambos), contesta el de
 *   sid mayor al HELLO del de sid menor.
 * - Las esperas cuentan desde que termina la transmisión propia y se alargan
 *   mientras el canal está ocupado (llega una trama), así que no dependen del
 *   largo de la respuesta. Un intercambio dura < cfg::ir::SESSION_MS desde la
 *   respuesta al HELLO.
 *
 * Payload (little endian, como la estampa):
 *   HELLO  sid u16, rid u16 (0 = petición), badge_no u16, nonce u32 (10 B)
 *          + caps u8, crc del avatar que ofrezco u16, si hay oferta  (13 B)
 *   CARD   sid u16, rid u16, estampa (64 B), token (8 B)             (76 B)
 *          + tiro de N3 (SHARE_BYTES), si el badge tiene uno          (94 B)
 *   ACK    sid u16, rid u16                                          (4 B)
 *   NACK   sid u16, rid u16, motivo u8                               (5 B)
 *
 * Token: la CARD de cada uno lleva tok = HMAC(K_mío, "XCHG" || mi no
 * || su no || su nonce)[0..7], calculado por la función Token que recibe
 * begin() (services/identity; nullptr = en ceros). Peer::localNonce es mi
 * nonce de la sesión, el que cubre el token que me llegó: el álbum lo guarda
 * para que tools/verify_album.py lo verifique. Un badge no puede verificar la
 * firma ni el token del otro (no tiene su clave): aquí solo se revisan la
 * versión y el dorsal.
 *
 * Tiro: el share Shamir del reto N3 (services/challenge_engine) viaja
 * al final de la CARD; una CARD de 76 B (sin tiro) sigue siendo válida.
 *
 * Avatar: las capacidades (ir_avatar::CAP_AVATAR) y el CRC del
 * avatar que ofrezco (0 = ninguno) van al final del HELLO; un badge sin
 * oferta manda el HELLO de 10 B de siempre y uno viejo ignora los 3 B
 * extra. La fase del avatar es de services/ir_avatar y empieza después del
 * ACK: aquí solo se guarda lo que el otro anunció (Peer::caps, avatarCrc).
 *
 * Lógica pura: no transmite ni lee el reloj. services/ir_link le entrega las
 * tramas y el tiempo, y transmite lo que deja en outbox(). Se prueba en la PC.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "card.h"
#include "ir_frame.h"

namespace ir_session {

enum class State : uint8_t {
  Idle,       // No escucha (puerto inactivo)
  Listening,  // Puerto activo: contesta a quien busque
  Searching,  // Envía HELLO hasta que alguien conteste
  Exchanging, // Intercambio en curso
};

enum class Result : uint8_t {
  None,
  Ok,        // Llegó la estampa del otro
  NotFound,  // Nadie contestó en cfg::ir::SEARCH_MS
  Timeout,   // Se cortó a medio intercambio
  Rejected,  // El otro rechazó la estampa (NACK) o la suya no es válida
  Cancelled, // Cancelado por el usuario
};

const char *stateName(State state);
const char *resultName(Result result);

constexpr size_t TOKEN_BYTES = 8;
constexpr size_t SHARE_BYTES = 18; // Tiro de N3: x u16 + y (16 B)

struct Peer {
  uint16_t badgeNo;
  uint32_t nonce;
  card::Card card;
  uint8_t token[TOKEN_BYTES];
  uint32_t localNonce; // Mi nonce de la sesión: el que cubre su token
  // El otro confirmó que recibió mi estampa (su CARD o su ACK). Quien
  // contesta puede terminar en Ok sin confirmación si se pierde el ACK.
  bool confirmed;
  bool hasShare; // Su CARD traía tiro
  uint8_t share[SHARE_BYTES];
  uint8_t caps;       // Capacidades de su HELLO (0 si no trae)
  uint16_t avatarCrc; // CRC del avatar que ofrece (0 = ninguno)
};

class Session {
public:
  using Random = uint32_t (*)();
  /** Token de mi estampa hacia el badge `to` con su nonce (TOKEN_BYTES). */
  using Token = void (*)(uint16_t to, uint32_t nonce, uint8_t *out);

  /** `mine` debe vivir mientras exista la sesión (ya firmada). */
  void begin(const card::Card *mine, Random random, Token token = nullptr);
  /** Tiro que va en mi CARD (SHARE_BYTES, debe vivir); nullptr = sin tiro. */
  void setShare(const uint8_t *share) { share_ = share; }
  /** Lo que anuncia mi HELLO: caps = 0 manda el HELLO de 10 B de siempre. */
  void setAvatarOffer(uint8_t caps, uint16_t crc) {
    caps_ = caps;
    avatarCrc_ = crc;
  }

  /** Puerto activo: en reposo contesta a quien busque. */
  void setListening(bool on, uint32_t now);
  bool listening() const { return listening_; }

  /** Empieza a buscar; false si ya hay una búsqueda o un intercambio. */
  bool search(uint32_t now);
  void cancel(uint32_t now);

  void onFrame(const ir_frame::Frame &frame, uint32_t now);
  /** La trama que dio outbox() terminó de salir. */
  void onTxDone(uint32_t now);
  /** Esperas y timeouts; channelBusy = está llegando una trama. */
  void tick(uint32_t now, bool channelBusy);

  /**
   * Trama lista para transmitir (nullptr si no hay o si aún no toca). Con el
   * canal ocupado espera, salvo la respuesta a un HELLO, que se descarta
   * (otro puerto contestó primero). Quien la transmite llama a taken().
   */
  const ir_frame::Frame *outbox(uint32_t now, bool channelBusy);
  void taken(uint32_t now);

  State state() const { return state_; }
  /** Resultado del último intercambio terminado. */
  Result result() const { return result_; }
  /** El último intercambio lo empezó este badge (buscando). */
  bool initiator() const { return initiator_; }
  const Peer &peer() const { return peer_; }
  /** Duración del último intercambio (del HELLO contestado al final). */
  uint32_t lastDurationMs() const { return duration_; }
  /** Ids del último intercambio y su inicio (HELLO contestado), para la
   * fase del avatar. */
  uint16_t sid() const { return sid_; }
  uint16_t rid() const { return rid_; }
  uint32_t startedAt() const { return startedAt_; }

  /** true una vez tras cada cambio de estado. */
  bool takeChanged();
  /** true una vez tras terminar cada intercambio (result() es válido). */
  bool takeFinished();

private:
  uint16_t randomId();
  uint32_t backoff();
  void setState(State state);
  void finish(Result result, uint32_t now);
  void wait(uint32_t now, uint32_t ms);
  void send(uint32_t readyAt, bool dropIfBusy);
  void queueHello(uint32_t readyAt, bool reply);
  void queueCard(uint32_t now);
  void queueShort(ir_frame::Type type, uint8_t reason, uint32_t now);
  void onHello(const uint8_t *p, size_t length, uint32_t now);
  void onCard(const uint8_t *p, size_t length, uint32_t now);
  void onWaitExpired(uint32_t now);
  bool matches(const uint8_t *p) const;

  const card::Card *mine_ = nullptr;
  Random random_ = nullptr;
  Token token_ = nullptr;
  const uint8_t *share_ = nullptr;
  uint8_t caps_ = 0;
  uint16_t avatarCrc_ = 0;
  State state_ = State::Idle;
  Result result_ = Result::None;
  bool listening_ = false;
  bool initiator_ = false;
  bool haveCard_ = false;
  bool changed_ = false;
  bool finished_ = false;
  uint16_t sid_ = 0;
  uint16_t rid_ = 0;
  uint32_t nonce_ = 0;
  uint8_t seq_ = 0;
  Peer peer_ = {};

  ir_frame::Frame out_ = {};
  bool outPending_ = false;
  bool outDropIfBusy_ = false;
  uint32_t outReadyAt_ = 0;
  bool txInFlight_ = false;
  Result finishAfterTx_ = Result::None;

  bool waiting_ = false;
  uint32_t waitMs_ = 0;
  uint32_t deadline_ = 0;
  uint8_t retries_ = 0;
  uint32_t searchUntil_ = 0;
  uint32_t sessionUntil_ = 0;
  uint32_t helloAt_ = 0; // Inicio del último HELLO enviado buscando
  uint32_t startedAt_ = 0;
  uint32_t duration_ = 0;
};

} // namespace ir_session
