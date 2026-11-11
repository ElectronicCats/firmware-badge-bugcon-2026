/**
 * @file challenge_engine.cpp
 * @brief Etapas de N3, verificación de flags por hash y tiros recolectados.
 */
#include "challenge_engine.h"

#include <esp_partition.h>
#include <mbedtls/sha256.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../utils/log.h"
#include "album.h"
#include "ir_link.h"
#include "storage.h"

namespace challenge_engine {
namespace {

constexpr const char *TAG = "retos";

constexpr specials::Id STAGES[] = {specials::Id::Stage1, specials::Id::Stage2,
                                   specials::Id::Stage3,
                                   specials::Id::VillaCtf};
constexpr size_t COUNT = sizeof(STAGES) / sizeof(STAGES[0]);
static_assert(VILLA_STAGE == COUNT - 1 && FINAL_STAGE + 1 == VILLA_STAGE,
              "la cadena N3 va primero y el reto de villas al final");
constexpr size_t N3 = FINAL_STAGE + 1; // Etapas de la cabecera

constexpr char DOMAIN[] = "BB26FLAG";

// Cabecera de la partición vestidor (offset 0). La genera
// tools/challenges/; si cambia, cambiar MAGIC.
constexpr char MAGIC[8] = {'B', 'B', '2', '6', 'V', 'S', 'T', '2'};
struct Vestidor {
  char magic[8];
  uint8_t hash[N3][HASH_BYTES];    // 0x008
  uint8_t share[SHARE_BYTES];      // 0x068: mi tiro
  uint16_t shares;                 // 0x07A: x en la tabla de tiros (1..n)
  uint8_t reserved[4];             // 0x07C
  char cipher[512];                // 0x080: etapa 1, renglones de ≤ 40
  char hint[N3][128];              // 0x280: renglones de ≤ 32
};
static_assert(sizeof(Vestidor) == 0x400, "la cabecera del vestidor mide 1 KB");

// Bloque del reto de villas, independiente de la cabecera (un vestidor sin
// N3 puede traerlo, y uno de antes sin él sigue valiendo para N3). Lo genera
// tools/challenges/; si cambia, cambiar VILLA_MAGIC.
constexpr uint32_t VILLA_AT = 0x3000;
constexpr char VILLA_MAGIC[8] = {'B', 'B', '2', '6', 'V', 'L', 'A', '1'};
struct Villa {
  char magic[8];
  uint8_t hash[HASH_BYTES]; // 0x08: SHA-256("BB26FLAG" || 4 || flag)
  char hint[128];           // 0x28: renglones de ≤ 32
};
static_assert(sizeof(Villa) == 0xA8, "el bloque de villas mide 168 B");

// Tabla de tiros: COMMIT_BYTES por x = 1..shares,
// SHA-256("BB26TIRO" || tiro)[:8]. Un tiro que no coincide es inventado.
constexpr uint32_t TABLE_AT = 0x2000;
constexpr size_t COMMIT_BYTES = 8;
constexpr char SHARE_DOMAIN[] = "BB26TIRO";

const esp_partition_t *part = nullptr;
Vestidor vestidor;
bool loaded = false;
Villa villa;
bool villaLoaded = false;

constexpr const char *FILE_NAME = "chal.bin";
constexpr uint16_t FILE_VERSION = 1;
uint8_t received[cfg::challenges::MAX_SHARES][SHARE_BYTES];
size_t receivedCount = 0;

uint16_t xOf(const uint8_t *share) { return share[0] | share[1] << 8; }

// Lee un bloque del vestidor que empieza con su magic de 8 B.
bool readBlock(uint32_t at, void *out, size_t size, const char *magic) {
  return part != nullptr && esp_partition_read(part, at, out, size) == ESP_OK &&
         memcmp(out, magic, 8) == 0;
}

void loadVestidor() {
  part = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA,
      static_cast<esp_partition_subtype_t>(cfg::storage::VESTIDOR_SUBTYPE),
      cfg::storage::VESTIDOR_LABEL);
  loaded = readBlock(0, &vestidor, sizeof(vestidor), MAGIC);
  if (loaded) {
    vestidor.cipher[sizeof(vestidor.cipher) - 1] = '\0';
    for (auto &h : vestidor.hint) {
      h[sizeof(h) - 1] = '\0';
    }
  }
  villaLoaded = readBlock(VILLA_AT, &villa, sizeof(villa), VILLA_MAGIC);
  if (villaLoaded) {
    villa.hint[sizeof(villa.hint) - 1] = '\0';
  }
}

// Hash de la flag de la etapa; nullptr si su bloque no está en el vestidor.
const uint8_t *expectedHash(size_t stage) {
  if (stage == VILLA_STAGE) {
    return villaLoaded ? villa.hash : nullptr;
  }
  return loaded ? vestidor.hash[stage] : nullptr;
}

// El tiro está en la tabla del vestidor: sin esto, tiros inventados
// por IR llenarían chal.bin u ocuparían la x de un badge real.
bool legitimate(const uint8_t *share) {
  const uint16_t x = xOf(share);
  uint8_t expected[COMMIT_BYTES];
  if (!loaded || x == 0 || x > vestidor.shares ||
      esp_partition_read(part, TABLE_AT + (x - 1) * COMMIT_BYTES, expected,
                         sizeof(expected)) != ESP_OK) {
    return false;
  }
  uint8_t hash[32];
  mbedtls_sha256_context ctx;
  mbedtls_sha256_init(&ctx);
  mbedtls_sha256_starts(&ctx, 0);
  mbedtls_sha256_update(&ctx, reinterpret_cast<const uint8_t *>(SHARE_DOMAIN),
                        sizeof(SHARE_DOMAIN) - 1);
  mbedtls_sha256_update(&ctx, share, SHARE_BYTES);
  mbedtls_sha256_finish(&ctx, hash);
  mbedtls_sha256_free(&ctx);
  return memcmp(hash, expected, COMMIT_BYTES) == 0;
}

void onLinkChanged(const Event &event, void *) {
  const ir_session::Peer &peer = ir_link::peer();
  if (static_cast<ir_session::Result>(event.value) == ir_session::Result::Ok &&
      peer.hasShare) {
    addShare(peer.share);
  }
}

} // namespace

bool init() {
  loadVestidor();
  if (loaded) {
    ir_link::setShare(vestidor.share);
  }
  uint16_t version = 0;
  const int32_t length =
      storage::load(FILE_NAME, version, received, sizeof(received));
  if (length >= 0 && version == FILE_VERSION && length % SHARE_BYTES == 0) {
    receivedCount = length / SHARE_BYTES;
  }
  LOG_I(TAG, "vestidor %s, villas %s, %u tiros", loaded ? "OK" : "vacío",
        villaLoaded ? "OK" : "no", static_cast<unsigned>(shareCount()));
  return event_bus::subscribe(EventType::IrLinkChanged, onLinkChanged);
}

bool available(size_t stage) { return expectedHash(stage) != nullptr; }

size_t count() { return COUNT; }

State state(size_t stage) {
  if (specials::owned(STAGES[stage])) {
    return State::Solved;
  }
  if (stage == VILLA_STAGE) {
    return specials::owned(specials::Id::VillaTour) ? State::Open
                                                    : State::Locked;
  }
  return stage == 0 || state(stage - 1) == State::Solved ? State::Open
                                                         : State::Locked;
}

const char *stateName(State state) {
  constexpr const char *NAMES[] = {"bloqueada", "abierta", "superada"};
  return NAMES[static_cast<uint8_t>(state)];
}

specials::Id award(size_t stage) { return STAGES[stage]; }

const char *hint(size_t stage) {
  if (expectedHash(stage) == nullptr || state(stage) == State::Locked) {
    return nullptr;
  }
  return stage == VILLA_STAGE ? villa.hint : vestidor.hint[stage];
}

const char *cipher() { return loaded ? vestidor.cipher : nullptr; }

void flagHash(uint8_t number, const char *flag, size_t length, uint8_t *out) {
  mbedtls_sha256_context ctx;
  mbedtls_sha256_init(&ctx);
  mbedtls_sha256_starts(&ctx, 0);
  mbedtls_sha256_update(&ctx, reinterpret_cast<const uint8_t *>(DOMAIN),
                        sizeof(DOMAIN) - 1);
  mbedtls_sha256_update(&ctx, &number, 1);
  mbedtls_sha256_update(&ctx, reinterpret_cast<const uint8_t *>(flag), length);
  mbedtls_sha256_finish(&ctx, out);
  mbedtls_sha256_free(&ctx);
}

Result submit(const char *flag, size_t &stage) {
  while (*flag == ' ') {
    ++flag;
  }
  size_t length = strlen(flag);
  while (length > 0 && flag[length - 1] == ' ') {
    --length;
  }
  // Los hashes se leen del flash: comparar en tiempo constante no protege
  // nada.
  for (stage = 0; stage < COUNT; ++stage) {
    const uint8_t *expected = expectedHash(stage);
    uint8_t hash[HASH_BYTES];
    flagHash(stage + 1, flag, length, hash);
    if (expected != nullptr && memcmp(hash, expected, HASH_BYTES) == 0) {
      break;
    }
  }
  if (stage == COUNT) {
    return Result::Wrong;
  }
  if (state(stage) == State::Locked) {
    LOG_I(TAG, "etapa %u: flag correcta, pero bloqueada",
          static_cast<unsigned>(stage + 1));
    return Result::Locked;
  }
  const album::Result r = specials::award(STAGES[stage]);
  LOG_I(TAG, "etapa %u superada (%s)", static_cast<unsigned>(stage + 1),
        album::resultName(r));
  return r == album::Result::Added || r == album::Result::Duplicate
             ? Result::Solved
             : Result::Error;
}

ShareResult addShare(const uint8_t *share) {
  const uint16_t x = xOf(share);
  if (!legitimate(share)) {
    LOG_W(TAG, "tiro %u: no es legítimo", x);
    return ShareResult::Fake;
  }
  if (x == xOf(vestidor.share)) {
    return ShareResult::Duplicate;
  }
  for (size_t i = 0; i < receivedCount; ++i) {
    if (xOf(received[i]) == x) {
      return ShareResult::Duplicate;
    }
  }
  if (receivedCount >= cfg::challenges::MAX_SHARES) {
    LOG_W(TAG, "tiro %u: ya no caben", x);
    return ShareResult::Full;
  }
  memcpy(received[receivedCount], share, SHARE_BYTES);
  if (!storage::save(FILE_NAME, FILE_VERSION, received,
                     (receivedCount + 1) * SHARE_BYTES)) {
    LOG_W(TAG, "tiro %u: no se pudo guardar", x);
    return ShareResult::Error;
  }
  ++receivedCount;
  LOG_I(TAG, "tiro %u guardado (%u)", x, static_cast<unsigned>(shareCount()));
  return ShareResult::Added;
}

size_t shareCount() { return (loaded ? 1 : 0) + receivedCount; }

const uint8_t *share(size_t i) {
  if (loaded) {
    if (i == 0) {
      return vestidor.share;
    }
    --i;
  }
  return i < receivedCount ? received[i] : nullptr;
}

bool clearShares() {
  receivedCount = 0;
  return !storage::exists(FILE_NAME) || storage::remove(FILE_NAME);
}

} // namespace challenge_engine
