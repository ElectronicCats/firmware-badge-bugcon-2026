/**
 * @file ir_avatar.h
 * @brief Avatar por IR después de la estampa: lo que cada badge
 * se manda tras el ACK de services/ir_session, dentro de la postura de
 * cfg::ir::POSTURE_MS que dos personas sostienen los badges juntos.
 *
 * Qué viaja: el avatar de 64×64 (BYTES = 512 B, 1 bpp, filas completas, MSB
 * primero, 1 = blanco), partido en CHUNKS trozos de ≤ CHUNK B. El badge lo
 * saca de su avatar de 96×96 con reduce() (promedio por área + Floyd-
 * Steinberg: reducir por mayoría borra los grises del tramado). El tramado no
 * se comprime (PackBits sale más grande que el crudo), así que no hay códec.
 *
 * Negociación: el HELLO de ir_session anuncia las capacidades (CAP_AVATAR) y
 * el CRC del avatar que ofrece cada uno (crcOf(); 0 = ninguno). negotiate()
 * dice si hay fase y qué quiere recibir cada quien ("ya tengo el tuyo" =
 * el CRC que anunció es el que ya guardo). Sin capacidad en alguno de los
 * dos (firmware viejo o interruptor apagado) o sin nada que ofrecer, no hay
 * fase y el intercambio termina como siempre. Un maestro de villa solo
 * transmite: pasa receive = false.
 *
 * Trama AVDATA (ir_frame::Type::AvatarData), payload:
 *   sid u16, rid u16     los de la sesión de la estampa
 *   idx u8               bits 0-5: trozo (NO_CHUNK = sin datos);
 *                        bit 6: polaridad (1 = el trozo va invertido);
 *                        bit 7: FIN (mi última trama, no se contesta)
 *   ack u16              máscara de los trozos del otro que ya tengo
 *                        (FULL = los tengo todos o no los quiero)
 *   datos ≤ CHUNK B      el trozo `idx`
 * La polaridad se escoge por trozo: el que tenga menos unos (un 1 dura casi el
 * doble que un 0 en el aire y los avatares claros son casi todo 1), así
 * ningún trozo pasa del 50 % de unos. La integridad de cada trama es el
 * CRC-16 de BugBeam; al completar, el CRC-16 de la imagen debe ser el que el
 * otro anunció, o se descarta y se vuelve a pedir.
 *
 * Turnos (half-duplex, como la CARD): quien buscó en ir_session (A) manda y
 * reintenta; quien contestó (B) solo responde a cada trama de A. La primera
 * de A no lleva datos (solo su `ack`: dice si quiere el de B) y B ya contesta
 * con su primer trozo; después cada trama lleva un trozo del que la manda y
 * confirma lo que llegó, así los dos sentidos avanzan a la par y las pérdidas
 * se reponen con la máscara: se reenvía solo lo que el otro no marca. Cuando
 * A ya tiene todo y B confirmó todo lo de A, manda FIN y termina; B, al
 * recibirlo, también. Tras AVATAR_RETRIES intentos seguidos sin avance (sin
 * respuesta, o respuestas sin nada nuevo), A se rinde (postura rota); B, que
 * ya tiene todo, solo espera LINGER_MS por si A repite, y si aún le falta
 * algo, AVATAR_SILENCE_MS. Todo termina a más tardar a cfg::ir::POSTURE_MS
 * del HELLO contestado.
 *
 * Lógica pura (sin Arduino ni reloj), con la misma interfaz que ir_session:
 * services/ir_link le entrega las tramas y el tiempo y transmite lo que deja
 * en outbox(). Se prueba en la PC (tools/test_ir_avatar.py).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../config/badge_config.h"
#include "ir_frame.h"

namespace ir_avatar {

constexpr size_t BYTES = cfg::ir::AVATAR_BYTES;
constexpr size_t CHUNK = cfg::ir::AVATAR_CHUNK;
constexpr uint8_t CHUNKS = (BYTES + CHUNK - 1) / CHUNK;
constexpr uint16_t FULL = static_cast<uint16_t>((1u << CHUNKS) - 1);
constexpr uint8_t NO_CHUNK = 0x3F;
constexpr uint8_t CAP_AVATAR = 0x01; // Bit 0 de las capacidades del HELLO
// sid, rid, idx, ack
constexpr size_t HEADER_BYTES = 7;
static_assert(CHUNKS <= 16 && CHUNKS < NO_CHUNK, "la máscara es de 16 bits");
static_assert(HEADER_BYTES + CHUNK <= ir_frame::MAX_PAYLOAD,
              "el trozo no cabe en una trama");

/** CRC-16 de la imagen de BYTES; nunca 0 (0 = "sin avatar" en el HELLO). */
uint16_t crcOf(const uint8_t *image);

/**
 * Reduce el avatar de la estampa (cfg::card::AVATAR_BYTES, 96×96) a BYTES
 * (64×64). `dst` no puede ser `src`.
 */
void reduce(const uint8_t *src, uint8_t *dst);

struct Plan {
  bool run;     // Hay fase de avatar
  bool receive; // Quiero el avatar del otro
};

/**
 * @param myCaps/myCrc  lo que anuncia mi HELLO (caps = 0 si el interruptor
 *                      está apagado; crc = 0 si no tengo avatar o no lo
 * comparto)
 * @param canReceive    false en un maestro de villa
 * @param peerCaps/peerCrc  lo que anunció el otro
 * @param haveCrc       CRC del avatar de ese dorsal que ya guardo (0 = ninguno)
 */
Plan negotiate(uint8_t myCaps, uint16_t myCrc, bool canReceive,
               uint8_t peerCaps, uint16_t peerCrc, uint16_t haveCrc);

enum class Result : uint8_t {
  None,
  Done,      // Los dos tienen lo que querían
  Stalled,   // Se rindió o el otro se fue; lo que llegó está en received()
  Capped,    // Llegó cfg::ir::POSTURE_MS
  Cancelled, // Cancelado por el usuario
};
const char *resultName(Result result);

struct Params {
  bool initiator; // Quien buscó en ir_session
  uint16_t sid;
  uint16_t rid;
  uint32_t startedAt;  // ir_session::startedAt(): HELLO contestado
  const uint8_t *mine; // BYTES a mandar (debe vivir); nullptr = nada
  bool receive;        // Plan::receive
  uint16_t peerCrc;    // El que anunció (verifica lo que llegue)
};

class Session {
public:
  using Random = uint32_t (*)();

  void begin(Random random) { random_ = random; }

  /**
   * Arranca la fase después de ir_session. false si no hay tiempo (quedan
   * menos de cfg::ir::AVATAR_MIN_MS) o ya hay una en curso.
   */
  bool start(const Params &params, uint32_t now);
  void cancel(uint32_t now);

  void onFrame(const ir_frame::Frame &frame, uint32_t now);
  void onTxDone(uint32_t now);
  void tick(uint32_t now, bool channelBusy);
  /** Trama lista para transmitir (nullptr si no hay o no toca aún). */
  const ir_frame::Frame *outbox(uint32_t now, bool channelBusy);
  void taken(uint32_t now);

  bool active() const { return active_; }
  /** Ya llegó una trama del otro (si no, quien contestó puede ceder el
   * puerto a un HELLO nuevo: el que buscó no llegó o se fue). */
  bool heard() const { return heard_; }
  Result result() const { return result_; }
  /** true una vez al terminar (result() es válido). */
  bool takeFinished();
  /** true una vez tras cada avance de los trozos (para la barra de LEDs). */
  bool takeProgress();

  /** Llegó el avatar completo y con el CRC anunciado: image() es válida. */
  bool received() const { return rxOk_; }
  const uint8_t *image() const { return rx_; }
  /** El otro confirmó todo lo mío (con nada que mandar, false). */
  bool delivered() const { return mine_ != nullptr && peerMask_ == FULL; }
  /** Trozos míos que el otro ya tiene / suyos que ya tengo, de CHUNKS. */
  uint8_t chunksSent() const;
  uint8_t chunksReceived() const;
  uint8_t corrupted() const { return corrupt_; }
  /** Duración de la última fase (del HELLO contestado al final). */
  uint32_t durationMs() const { return duration_; }

private:
  void finish(Result result, uint32_t now);
  void wait(uint32_t now, uint32_t ms);
  void send(uint32_t readyAt);
  void build(bool fin, uint32_t now);
  bool sendComplete() const { return mine_ == nullptr || peerMask_ == FULL; }
  bool allDone() const { return rxMask_ == FULL && sendComplete(); }
  void store(uint8_t chunk, bool inverted, const uint8_t *data);
  void onWaitExpired(uint32_t now);

  Random random_ = nullptr;
  bool active_ = false;
  bool initiator_ = false;
  bool finished_ = false;
  bool progress_ = false;
  Result result_ = Result::None;
  uint16_t sid_ = 0;
  uint16_t rid_ = 0;
  const uint8_t *mine_ = nullptr;
  bool receive_ = false;
  uint16_t peerCrc_ = 0;
  uint32_t startedAt_ = 0;
  uint32_t duration_ = 0;
  uint8_t seq_ = 0;

  bool heard_ = false;    // Ya llegó una trama del otro: su máscara es real
  uint16_t rxMask_ = 0;   // Trozos suyos que tengo (FULL si no los quiero)
  uint16_t peerMask_ = 0; // Trozos míos que tiene
  bool rxOk_ = false;
  uint8_t corrupt_ = 0;
  uint8_t futile_ = 0; // Intentos seguidos sin avance
  uint8_t rx_[BYTES] = {};

  ir_frame::Frame out_ = {};
  bool outPending_ = false;
  uint32_t outReadyAt_ = 0;
  bool txInFlight_ = false;
  bool finishAfterTx_ = false;

  bool waiting_ = false;
  uint32_t waitMs_ = 0;
  uint32_t deadline_ = 0;
};

} // namespace ir_avatar
