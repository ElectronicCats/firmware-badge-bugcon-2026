/**
 * @file ir_avatar.cpp
 * @brief Fase del avatar por IR: reducción, negociación y máquina de estados.
 */
#include "ir_avatar.h"

#include <string.h>

namespace ir_avatar {
namespace {

using ir_frame::Frame;
using ir_frame::Type;

constexpr uint8_t FLAG_INVERTED = 0x40;
constexpr uint8_t FLAG_FIN = 0x80;

constexpr size_t SRC_SIDE = cfg::card::AVATAR_WIDTH;
constexpr size_t DST_SIDE = cfg::ir::AVATAR_SIDE;
constexpr size_t SRC_ROW = SRC_SIDE / 8;
constexpr size_t DST_ROW = DST_SIDE / 8;
static_assert(cfg::card::AVATAR_WIDTH == cfg::card::AVATAR_HEIGHT &&
                  SRC_SIDE % 8 == 0 && DST_SIDE % 8 == 0,
              "el avatar es cuadrado y de filas completas");
static_assert(SRC_SIDE * 2 == DST_SIDE * 3,
              "reduce() está escrita para 96 -> 64 (3 de cada 2)");

void put16(uint8_t *p, uint16_t value) {
  p[0] = value & 0xFF;
  p[1] = value >> 8;
}

uint16_t get16(const uint8_t *p) {
  return static_cast<uint16_t>(p[0] | p[1] << 8);
}

bool reached(uint32_t now, uint32_t at) {
  return static_cast<int32_t>(now - at) >= 0;
}

uint8_t popcount(uint16_t mask) {
  return static_cast<uint8_t>(__builtin_popcount(mask));
}

size_t chunkLength(uint8_t chunk) {
  const size_t rest = BYTES - static_cast<size_t>(chunk) * CHUNK;
  return rest < CHUNK ? rest : CHUNK;
}

bool pixel(const uint8_t *image, size_t x, size_t y) {
  return image[y * SRC_ROW + (x >> 3)] >> (7 - (x & 7)) & 1;
}

} // namespace

uint16_t crcOf(const uint8_t *image) {
  const uint16_t crc = ir_frame::crc16(image, BYTES);
  return crc == 0 ? 1 : crc;
}

// Cada píxel de 64 cubre 1.5 de 96. En medios píxeles, el de salida x ocupa
// [3x, 3x+3) y el de entrada k [2k, 2k+2): el peso es el traslape (0..2) y el
// total 3 × 3 = 9. Floyd-Steinberg a 128 (7/16 3/16 5/16 1/16), con el error
// en dieciseisavos de nivel de gris.
void reduce(const uint8_t *src, uint8_t *dst) {
  int32_t errors[2][DST_SIDE + 2] = {};
  memset(dst, 0, BYTES);
  for (size_t y = 0; y < DST_SIDE; ++y) {
    int32_t *const cur = errors[y & 1] + 1;
    int32_t *const next = errors[(y & 1) ^ 1] + 1;
    memset(next - 1, 0, sizeof(errors[0]));
    for (size_t x = 0; x < DST_SIDE; ++x) {
      int32_t sum = 0;
      for (size_t ky = 3 * y / 2; ky <= (3 * y + 2) / 2; ++ky) {
        const int32_t wy = static_cast<int32_t>(
            (3 * y + 3 < 2 * ky + 2 ? 3 * y + 3 : 2 * ky + 2) -
            (3 * y > 2 * ky ? 3 * y : 2 * ky));
        for (size_t kx = 3 * x / 2; kx <= (3 * x + 2) / 2; ++kx) {
          const int32_t wx = static_cast<int32_t>(
              (3 * x + 3 < 2 * kx + 2 ? 3 * x + 3 : 2 * kx + 2) -
              (3 * x > 2 * kx ? 3 * x : 2 * kx));
          if (pixel(src, kx, ky)) {
            sum += wx * wy;
          }
        }
      }
      const int32_t value = (sum * 255 * 16 + 4) / 9 + cur[x];
      const bool on = value >= 128 * 16;
      const int32_t err = value - (on ? 255 * 16 : 0);
      if (on) {
        dst[y * DST_ROW + (x >> 3)] |= 0x80 >> (x & 7);
      }
      cur[x + 1] += err * 7 / 16;
      next[x - 1] += err * 3 / 16;
      next[x] += err * 5 / 16;
      next[x + 1] += err / 16;
    }
  }
}

Plan negotiate(uint8_t myCaps, uint16_t myCrc, bool canReceive,
               uint8_t peerCaps, uint16_t peerCrc, uint16_t haveCrc) {
  Plan plan = {};
  plan.run = (myCaps & peerCaps & CAP_AVATAR) != 0 && (myCrc | peerCrc) != 0;
  plan.receive = plan.run && canReceive && peerCrc != 0 && haveCrc != peerCrc;
  return plan;
}

const char *resultName(Result result) {
  constexpr const char *NAMES[] = {"none", "done", "stalled", "capped",
                                   "cancelled"};
  return NAMES[static_cast<size_t>(result)];
}

bool Session::start(const Params &params, uint32_t now) {
  if (active_ ||
      static_cast<int32_t>(params.startedAt + cfg::ir::POSTURE_MS - now) <
          static_cast<int32_t>(cfg::ir::AVATAR_MIN_MS)) {
    return false;
  }
  initiator_ = params.initiator;
  sid_ = params.sid;
  rid_ = params.rid;
  mine_ = params.mine;
  receive_ = params.receive;
  peerCrc_ = params.peerCrc;
  startedAt_ = params.startedAt;
  active_ = true;
  finished_ = false;
  progress_ = false;
  result_ = Result::None;
  heard_ = false;
  rxMask_ = receive_ ? 0 : FULL;
  peerMask_ = 0;
  rxOk_ = false;
  corrupt_ = 0;
  futile_ = 0;
  outPending_ = false;
  txInFlight_ = false;
  finishAfterTx_ = false;
  waiting_ = false;
  if (initiator_) {
    build(false, now); // Saludo sin datos: dice si quiero el suyo
  } else {
    wait(now, cfg::ir::AVATAR_SILENCE_MS);
  }
  return true;
}

void Session::cancel(uint32_t now) {
  if (active_) {
    finish(Result::Cancelled, now);
  }
}

void Session::onFrame(const Frame &frame, uint32_t now) {
  if (!active_ || frame.type != Type::AvatarData ||
      frame.length < HEADER_BYTES || get16(frame.payload) != sid_ ||
      get16(frame.payload + 2) != rid_) {
    return;
  }
  const uint8_t idx = frame.payload[4];
  const uint8_t chunk = idx & NO_CHUNK;
  const size_t length = frame.length - HEADER_BYTES;
  const bool hasData = chunk != NO_CHUNK;
  if (hasData && (chunk >= CHUNKS || length != chunkLength(chunk))) {
    return; // No es de este avatar
  }
  const uint16_t oldPeer = peerMask_;
  const uint16_t oldRx = rxMask_;
  heard_ = true;
  peerMask_ = get16(frame.payload + 5) & FULL;
  if (hasData && receive_ && !(rxMask_ & 1u << chunk)) {
    store(chunk, idx & FLAG_INVERTED, frame.payload + HEADER_BYTES);
  }
  const bool changed = peerMask_ != oldPeer || rxMask_ != oldRx;
  progress_ = progress_ || changed;

  if (idx & FLAG_FIN) {
    finish(allDone() ? Result::Done : Result::Stalled, now);
    return;
  }
  if (!initiator_) {
    build(false, now); // Contesta a cada trama de A
    return;
  }
  futile_ = changed ? 0 : futile_ + 1;
  if (futile_ > cfg::ir::AVATAR_RETRIES) {
    finish(Result::Stalled, now);
  } else if (allDone()) {
    build(true, now);
    finishAfterTx_ = true;
  } else {
    build(false, now);
  }
}

void Session::onTxDone(uint32_t now) {
  txInFlight_ = false;
  if (!active_) {
    return;
  }
  if (finishAfterTx_) {
    finish(Result::Done, now);
  } else {
    // B, con todo en su sitio, solo espera por si A repite (se perdió mi
    // última respuesta); si aún falta algo, espera a que A vuelva.
    wait(now, initiator_  ? cfg::ir::REPLY_MS
              : allDone() ? cfg::ir::LINGER_MS
                          : cfg::ir::AVATAR_SILENCE_MS);
  }
}

void Session::tick(uint32_t now, bool channelBusy) {
  if (!active_) {
    return;
  }
  if (reached(now, startedAt_ + cfg::ir::POSTURE_MS)) {
    finish(Result::Capped, now);
    return;
  }
  if (txInFlight_ || !waiting_) {
    return;
  }
  if (channelBusy) {
    // Llega una trama: la espera vuelve a contar desde que termine.
    if (!reached(deadline_, now + waitMs_)) {
      deadline_ = now + waitMs_;
    }
  } else if (reached(now, deadline_)) {
    onWaitExpired(now);
  }
}

const Frame *Session::outbox(uint32_t now, bool channelBusy) {
  if (!active_ || !outPending_ || txInFlight_ || channelBusy ||
      !reached(now, outReadyAt_)) {
    return nullptr;
  }
  return &out_;
}

void Session::taken(uint32_t) {
  outPending_ = false;
  txInFlight_ = true;
  waiting_ = false;
}

bool Session::takeFinished() {
  const bool value = finished_;
  finished_ = false;
  return value;
}

bool Session::takeProgress() {
  const bool value = progress_;
  progress_ = false;
  return value;
}

uint8_t Session::chunksSent() const {
  return mine_ == nullptr ? 0 : popcount(peerMask_);
}

uint8_t Session::chunksReceived() const {
  return receive_ ? popcount(rxMask_) : 0;
}

// --- Privadas ----------------------------------------------------------------
void Session::finish(Result result, uint32_t now) {
  result_ = result;
  duration_ = now - startedAt_;
  active_ = false;
  outPending_ = false;
  waiting_ = false;
  finished_ = true;
}

void Session::wait(uint32_t now, uint32_t ms) {
  waiting_ = true;
  waitMs_ = ms;
  deadline_ = now + ms;
}

void Session::send(uint32_t readyAt) {
  outPending_ = true;
  outReadyAt_ = readyAt;
  waiting_ = false;
}

// Arma mi siguiente trama: el primer trozo mío que el otro no marca (menos
// el saludo de A, que aún no sabe qué falta), invertido si así tiene menos
// unos, con mi máscara de lo que ya tengo.
void Session::build(bool fin, uint32_t now) {
  uint8_t chunk = NO_CHUNK;
  if (!fin && heard_ && mine_ != nullptr && peerMask_ != FULL) {
    chunk = static_cast<uint8_t>(__builtin_ctz(~peerMask_ & FULL));
  }
  out_.type = Type::AvatarData;
  out_.seq = ++seq_;
  out_.length = HEADER_BYTES;
  put16(out_.payload, sid_);
  put16(out_.payload + 2, rid_);
  uint8_t idx = chunk | (fin ? FLAG_FIN : 0);
  if (chunk != NO_CHUNK) {
    const size_t length = chunkLength(chunk);
    const uint8_t *const data = mine_ + static_cast<size_t>(chunk) * CHUNK;
    size_t ones = 0;
    for (size_t i = 0; i < length; ++i) {
      ones += static_cast<size_t>(__builtin_popcount(data[i]));
    }
    const uint8_t flip = 2 * ones > 8 * length ? 0xFF : 0x00;
    if (flip != 0) {
      idx |= FLAG_INVERTED;
    }
    for (size_t i = 0; i < length; ++i) {
      out_.payload[HEADER_BYTES + i] = data[i] ^ flip;
    }
    out_.length = static_cast<uint8_t>(HEADER_BYTES + length);
  }
  out_.payload[4] = idx;
  put16(out_.payload + 5, rxMask_);
  send(now);
}

void Session::store(uint8_t chunk, bool inverted, const uint8_t *data) {
  const size_t length = chunkLength(chunk);
  uint8_t *const dst = rx_ + static_cast<size_t>(chunk) * CHUNK;
  for (size_t i = 0; i < length; ++i) {
    dst[i] = inverted ? static_cast<uint8_t>(~data[i]) : data[i];
  }
  rxMask_ |= static_cast<uint16_t>(1u << chunk);
  if (rxMask_ == FULL) {
    if (crcOf(rx_) == peerCrc_) {
      rxOk_ = true;
    } else {
      rxMask_ = 0; // Se descarta y el otro lo manda de nuevo
      ++corrupt_;
    }
  }
}

void Session::onWaitExpired(uint32_t now) {
  waiting_ = false;
  if (!initiator_) {
    // A no volvió a hablar: se fue o ya no necesita nada.
    finish(allDone() ? Result::Done : Result::Stalled, now);
  } else if (++futile_ > cfg::ir::AVATAR_RETRIES) {
    finish(Result::Stalled, now);
  } else {
    send(now + cfg::ir::BACKOFF_MIN_MS +
         random_() % (cfg::ir::BACKOFF_MAX_MS - cfg::ir::BACKOFF_MIN_MS + 1));
  }
}

} // namespace ir_avatar
