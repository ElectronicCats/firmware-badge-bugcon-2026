/**
 * @file ir_frame.h
 * @brief Tramas BugBeam: codificación a tiempos IR,
 * decodificación y CRC-16.
 *
 * Capa física: portadora de 36 kHz (la pone ir_transmitter), distancia de
 * pulso. Una trama son tiempos en µs alternando marca y espacio:
 *
 *   [marca líder][espacio líder] { [marca][espacio 0|1] } × 8·bytes [marca]
 *
 * Bytes, MSB primero: [ver:4|tipo:4][seq][len][payload ≤ 96][CRC-16 BE]. El
 * CRC es CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) de cabecera y payload.
 * El bit se decide por el periodo marca + espacio: el TSOP alarga o acorta la
 * marca, pero respeta el periodo.
 *
 * Lógica pura (sin Arduino ni hardware): se prueba también en la PC.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../config/badge_config.h"

namespace ir_frame {

constexpr uint8_t VERSION = 1;
constexpr size_t HEADER_BYTES = 3;
constexpr size_t CRC_BYTES = 2;
constexpr size_t MAX_PAYLOAD = cfg::ir::BEAM_MAX_PAYLOAD;
constexpr size_t MAX_BYTES = HEADER_BYTES + MAX_PAYLOAD + CRC_BYTES;
// Líder (2) + marca y espacio por bit + marca final.
constexpr size_t MAX_DURATIONS = 2 + 16 * MAX_BYTES + 1;
static_assert(MAX_DURATIONS <= cfg::ir::MAX_PULSES,
              "el receptor no guarda una trama BugBeam completa");

/** Tipo de mensaje (4 bits). Los reservados no se usan. */
enum class Type : uint8_t {
  Ping = 0,      // Pruebas y diagnóstico (consola); payload libre
  Hello = 1,     // Inicio de sesión
  CardOffer = 2, // Reservado
  Card = 3,      // Estampa + token
  Ack = 4,
  Nack = 5,
  GameCommit = 6,  // Reservado (penales por IR)
  GameReveal = 7,  // Reservado (penales por IR)
  Share = 8,       // Reservado (los tiros de N3 van en la CARD)
  CupHello = 9,    // Sesión de la Copa por IR (services/cup_link)
  CupData = 10,    // Plantilla, semilla o táctica de una jugada
  CupAck = 11,     // Confirmación de la Copa por IR
  AvatarData = 12, // Trozo del avatar y confirmación (services/ir_avatar)
};

struct Frame {
  Type type;
  uint8_t seq;
  uint8_t length; // Bytes de payload
  uint8_t payload[MAX_PAYLOAD];
};

/** Tiempos de los símbolos en µs (cfg::ir::BEAM_*; `ir timing` los ajusta). */
struct Timing {
  uint16_t leaderMark;
  uint16_t leaderSpace;
  uint16_t mark;
  uint16_t zeroSpace;
  uint16_t oneSpace;
};
extern const Timing DEFAULT_TIMING;

/** Tiempos coherentes: marca y espacios > 0 y el 1 más largo que el 0. */
bool valid(const Timing &timing);

uint16_t crc16(const uint8_t *data, size_t length, uint16_t crc = 0xFFFF);

/**
 * Codifica la trama en `out` (marca, espacio, ...).
 * @return Duraciones escritas; 0 si el payload es muy largo o no cabe.
 */
size_t encode(const Frame &frame, const Timing &timing, uint16_t *out,
              size_t maxLength);

enum class Status : uint8_t {
  Ok,
  NotBeam,    // No tiene la forma de BugBeam (otro control, ruido)
  BadLength,  // Forma correcta pero `len` no coincide (trama cortada)
  BadCrc,     // Bits corruptos
  BadVersion, // CRC correcto pero de otra versión del protocolo
};
const char *statusName(Status status);

/** Decodifica tiempos crudos (como los entrega ir_receiver). */
Status decode(const uint16_t *durations, size_t length, const Timing &timing,
              Frame &out);

/** Tiempo en el aire en µs con `payloadLength` bytes, en el peor caso
 * (todos los bits en 1). */
uint32_t airtimeUs(size_t payloadLength, const Timing &timing);

const char *typeName(Type type);

} // namespace ir_frame
