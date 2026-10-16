/**
 * @file ir_frame.cpp
 * @brief Codificación y decodificación de tramas BugBeam.
 */
#include "ir_frame.h"

#include <string.h>

namespace ir_frame {
namespace {

constexpr size_t MIN_BYTES = HEADER_BYTES + CRC_BYTES;

// Umbrales a medio camino entre los símbolos, derivados de los tiempos.
struct Thresholds {
  uint32_t leaderMinMark; // Entre la marca de un bit y la del líder
  uint32_t leaderMinPeriod;
  uint32_t bitMinPeriod; // Más corto: no es un bit (ruido)
  uint32_t oneMinPeriod; // Entre el periodo del 0 y el del 1
  uint32_t bitMaxPeriod; // Más largo: no es un bit
};

Thresholds thresholds(const Timing &t) {
  const uint32_t zero = t.mark + t.zeroSpace;
  const uint32_t one = t.mark + t.oneSpace;
  return {(static_cast<uint32_t>(t.leaderMark) + t.mark) / 2,
          (static_cast<uint32_t>(t.leaderMark) + t.leaderSpace) * 3 / 4,
          zero / 2, (zero + one) / 2, one * 3 / 2};
}

} // namespace

const Timing DEFAULT_TIMING = {
    cfg::ir::BEAM_LEADER_MARK_US, cfg::ir::BEAM_LEADER_SPACE_US,
    cfg::ir::BEAM_BIT_MARK_US, cfg::ir::BEAM_ZERO_SPACE_US,
    cfg::ir::BEAM_ONE_SPACE_US};

bool valid(const Timing &t) {
  return t.leaderMark > t.mark && t.leaderSpace > 0 && t.mark > 0 &&
         t.zeroSpace > 0 && t.oneSpace > t.zeroSpace;
}

uint16_t crc16(const uint8_t *data, size_t length, uint16_t crc) {
  for (size_t i = 0; i < length; ++i) {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (int bit = 0; bit < 8; ++bit) {
      crc = crc & 0x8000 ? static_cast<uint16_t>((crc << 1) ^ 0x1021)
                         : static_cast<uint16_t>(crc << 1);
    }
  }
  return crc;
}

size_t encode(const Frame &frame, const Timing &t, uint16_t *out,
              size_t maxLength) {
  if (frame.length > MAX_PAYLOAD) {
    return 0;
  }
  uint8_t bytes[MAX_BYTES];
  bytes[0] = static_cast<uint8_t>(VERSION << 4 |
                                  (static_cast<uint8_t>(frame.type) & 0x0F));
  bytes[1] = frame.seq;
  bytes[2] = frame.length;
  memcpy(bytes + HEADER_BYTES, frame.payload, frame.length);
  const size_t dataBytes = HEADER_BYTES + frame.length;
  const uint16_t crc = crc16(bytes, dataBytes);
  bytes[dataBytes] = crc >> 8;
  bytes[dataBytes + 1] = crc & 0xFF;
  const size_t total = dataBytes + CRC_BYTES;

  const size_t needed = 2 + 16 * total + 1;
  if (needed > maxLength) {
    return 0;
  }
  size_t n = 0;
  out[n++] = t.leaderMark;
  out[n++] = t.leaderSpace;
  for (size_t i = 0; i < total; ++i) {
    for (int bit = 7; bit >= 0; --bit) {
      out[n++] = t.mark;
      out[n++] = bytes[i] >> bit & 1 ? t.oneSpace : t.zeroSpace;
    }
  }
  out[n++] = t.mark;
  return n;
}

const char *statusName(Status status) {
  switch (status) {
  case Status::Ok:
    return "ok";
  case Status::NotBeam:
    return "no-beam";
  case Status::BadLength:
    return "len";
  case Status::BadCrc:
    return "crc";
  case Status::BadVersion:
    return "version";
  }
  return "?";
}

Status decode(const uint16_t *d, size_t n, const Timing &t, Frame &out) {
  const Thresholds th = thresholds(t);
  // Líder + 16 duraciones por byte + marca final.
  if (n < 3 + 16 * MIN_BYTES || (n - 3) % 16 != 0 || d[0] < th.leaderMinMark ||
      static_cast<uint32_t>(d[0]) + d[1] < th.leaderMinPeriod) {
    return Status::NotBeam;
  }
  const size_t total = (n - 3) / 16;
  if (total > MAX_BYTES) {
    return Status::NotBeam;
  }
  uint8_t bytes[MAX_BYTES];
  for (size_t i = 0; i < total; ++i) {
    uint8_t value = 0;
    for (size_t bit = 0; bit < 8; ++bit) {
      const size_t at = 2 + 16 * i + 2 * bit;
      const uint32_t period = static_cast<uint32_t>(d[at]) + d[at + 1];
      if (period < th.bitMinPeriod || period > th.bitMaxPeriod) {
        return Status::NotBeam;
      }
      value = static_cast<uint8_t>(value << 1 | (period >= th.oneMinPeriod));
    }
    bytes[i] = value;
  }
  const size_t payloadLength = bytes[2];
  if (payloadLength + MIN_BYTES != total) {
    return Status::BadLength;
  }
  const size_t dataBytes = HEADER_BYTES + payloadLength;
  const uint16_t crc =
      static_cast<uint16_t>(bytes[dataBytes] << 8 | bytes[dataBytes + 1]);
  if (crc16(bytes, dataBytes) != crc) {
    return Status::BadCrc;
  }
  if (bytes[0] >> 4 != VERSION) {
    return Status::BadVersion;
  }
  out.type = static_cast<Type>(bytes[0] & 0x0F);
  out.seq = bytes[1];
  out.length = static_cast<uint8_t>(payloadLength);
  memcpy(out.payload, bytes + HEADER_BYTES, payloadLength);
  return Status::Ok;
}

uint32_t airtimeUs(size_t payloadLength, const Timing &t) {
  const uint32_t bits = 8 * (payloadLength + MIN_BYTES);
  return t.leaderMark + t.leaderSpace + bits * (t.mark + t.oneSpace) + t.mark;
}

const char *typeName(Type type) {
  constexpr const char *NAMES[] = {"PING",    "HELLO",   "OFFER",   "CARD",
                                   "ACK",     "NACK",    "COMMIT",  "REVEAL",
                                   "SHARE",   "CUPHELLO", "CUPDATA", "CUPACK"};
  const size_t index = static_cast<size_t>(type);
  return index < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[index] : "?";
}

} // namespace ir_frame
