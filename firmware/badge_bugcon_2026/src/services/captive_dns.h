/**
 * @file captive_dns.h
 * @brief Respuesta DNS del portal cautivo (D-17, D-18): todo nombre tipo A
 * resuelve a la IP del AP.
 *
 * Así las sondas de conectividad del teléfono (connectivitycheck.gstatic.com,
 * captive.apple.com, www.msftconnecttest.com…) llegan al servidor HTTP del
 * badge, que las redirige a la página (wifi_config): el teléfono detecta un
 * portal y abre la página solo. Otros tipos (AAAA, HTTPS…) responden sin
 * registros, para que el teléfono no espere un timeout ni use IPv6.
 *
 * Sin dependencias del ESP: tools/test_captive_dns.py lo compila en la PC.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace captive_dns {

constexpr uint16_t PORT = 53;
constexpr size_t MAX_PACKET = 512; // Tope de DNS por UDP sin EDNS
constexpr uint32_t TTL_S = 60;
constexpr size_t ANSWER_BYTES = 16; // Puntero al nombre + A IN + TTL + 4 B

/**
 * Convierte en respuesta la consulta de `packet` (`length` bytes, búfer de
 * `size` bytes). Deja solo la pregunta (sin EDNS ni otros registros) y, si es
 * A IN, agrega la respuesta con `ip` (orden de red, a.b.c.d = ip[0..3]).
 * Regresa los bytes de la respuesta, o 0 si no es una consulta estándar con
 * una sola pregunta (no se responde).
 */
inline size_t reply(uint8_t *packet, size_t length, size_t size,
                    const uint8_t ip[4]) {
  constexpr size_t HEADER = 12;
  if (length < HEADER || length > size || (packet[2] & 0xF8) != 0 ||
      packet[4] != 0 || packet[5] != 1) {
    return 0; // Respuesta, opcode distinto de QUERY o QDCOUNT != 1
  }
  size_t at = HEADER;
  while (at < length && packet[at] != 0) {
    if (packet[at] > 63) {
      return 0; // Compresión o etiqueta inválida en una pregunta
    }
    at += 1 + packet[at];
  }
  at += 1 + 4; // Fin del nombre + QTYPE + QCLASS
  if (at > length) {
    return 0;
  }
  const bool typeA = packet[at - 4] == 0 && packet[at - 3] == 1 &&
                     packet[at - 2] == 0 && packet[at - 1] == 1;
  if (typeA && at + ANSWER_BYTES > size) {
    return 0;
  }
  packet[2] = 0x84 | (packet[2] & 0x01); // QR, AA y el RD de la consulta
  packet[3] = 0x80;                      // RA, NOERROR
  packet[6] = 0;
  packet[7] = typeA ? 1 : 0; // ANCOUNT
  for (size_t i = 8; i < HEADER; ++i) {
    packet[i] = 0; // NSCOUNT y ARCOUNT
  }
  if (!typeA) {
    return at;
  }
  const uint8_t answer[ANSWER_BYTES] = {
      0xC0,
      0x0C,
      0,
      1,
      0,
      1, // Nombre de la pregunta, tipo A, clase IN
      static_cast<uint8_t>(TTL_S >> 24),
      static_cast<uint8_t>(TTL_S >> 16),
      static_cast<uint8_t>(TTL_S >> 8),
      static_cast<uint8_t>(TTL_S),
      0,
      4,
      ip[0],
      ip[1],
      ip[2],
      ip[3]};
  for (size_t i = 0; i < ANSWER_BYTES; ++i) {
    packet[at + i] = answer[i];
  }
  return at + ANSWER_BYTES;
}

} // namespace captive_dns
