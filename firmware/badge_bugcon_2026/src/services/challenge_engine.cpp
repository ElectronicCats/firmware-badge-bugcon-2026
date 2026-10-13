/**
 * @file challenge_engine.cpp
 * @brief Etapas de N3 y verificación de flags por hash.
 */
#include "challenge_engine.h"

#include <mbedtls/sha256.h>
#include <string.h>

#include "../utils/log.h"
#include "album.h"

namespace challenge_engine {
namespace {

constexpr const char *TAG = "retos";

struct Stage {
  specials::Id award;
  const char *hint; // Renglones de ≤ 32 caracteres (6 px en 200 px)
  uint8_t hash[HASH_BYTES];
};

// DESARROLLO: hashes de las flags de prueba BB26{dev-previa},
// BB26{dev-vestidor} y BB26{dev-tanda}. F9.4 los cambia por los de las flags
// reales (tools/challenges/, privado) antes del RC; las pistas también son
// provisionales.
const Stage STAGES[] = {
    {specials::Id::Stage1,
     "Un mensaje cifrado se esconde\nen \"Acerca de\". La clave es\nde fútbol.",
     {0x76, 0x2D, 0xC5, 0x23, 0xE1, 0x5B, 0xCE, 0xE9, 0xFB, 0xC9, 0xA6,
      0xA9, 0xCF, 0x74, 0x12, 0xD2, 0x1B, 0xA7, 0xB2, 0x25, 0x38, 0x5F,
      0x28, 0x67, 0xE9, 0x46, 0xB9, 0x4E, 0xE5, 0xB4, 0x86, 0x8D}},
    {specials::Id::Stage2,
     "El vestidor está en el flash.\nLo que leíste en la Previa\nabre la "
     "puerta.",
     {0x06, 0x2A, 0x97, 0xA0, 0x0E, 0x5B, 0x80, 0x1F, 0xDD, 0x95, 0x31,
      0xB2, 0x4E, 0x2D, 0x19, 0xA4, 0xF0, 0x2E, 0xB5, 0x7A, 0xED, 0xDA,
      0xAC, 0xD1, 0x62, 0x46, 0x7F, 0xA4, 0x8F, 0xF5, 0x55, 0x71}},
    {specials::Id::Stage3,
     "Nadie gana la tanda solo:\njunta los tiros de otros\nbadges por IR.",
     {0x49, 0x44, 0x1B, 0x7D, 0x14, 0x8D, 0x35, 0xF3, 0x82, 0xEC, 0x46,
      0xA5, 0xFB, 0x73, 0xAE, 0x1E, 0xC5, 0xF1, 0x14, 0x47, 0xBF, 0x5A,
      0xBC, 0xED, 0x50, 0x4A, 0xB4, 0x28, 0x60, 0xB2, 0xFE, 0x65}},
};
constexpr size_t COUNT = sizeof(STAGES) / sizeof(STAGES[0]);

constexpr char DOMAIN[] = "BB26FLAG";

} // namespace

size_t count() { return COUNT; }

State state(size_t stage) {
  if (specials::owned(STAGES[stage].award)) {
    return State::Solved;
  }
  return stage == 0 || state(stage - 1) == State::Solved ? State::Open
                                                         : State::Locked;
}

const char *stateName(State state) {
  constexpr const char *NAMES[] = {"bloqueada", "abierta", "superada"};
  return NAMES[static_cast<uint8_t>(state)];
}

specials::Id award(size_t stage) { return STAGES[stage].award; }

const char *hint(size_t stage) {
  return state(stage) == State::Locked ? nullptr : STAGES[stage].hint;
}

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
  // Los hashes son públicos: comparar en tiempo constante no protege nada.
  for (stage = 0; stage < COUNT; ++stage) {
    uint8_t hash[HASH_BYTES];
    flagHash(stage + 1, flag, length, hash);
    if (memcmp(hash, STAGES[stage].hash, HASH_BYTES) == 0) {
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
  const album::Result r = specials::award(STAGES[stage].award);
  LOG_I(TAG, "etapa %u superada (%s)", static_cast<unsigned>(stage + 1),
        album::resultName(r));
  return r == album::Result::Added || r == album::Result::Duplicate
             ? Result::Solved
             : Result::Error;
}

} // namespace challenge_engine
