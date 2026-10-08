/**
 * @file identity.cpp
 * @brief Identidad en NVS y HMAC-SHA256 con el mbedTLS del core (§3.3).
 */
#include "identity.h"

#include <esp_mac.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../utils/log.h"
#include "storage.h"

namespace identity {

const char DEV_MASTER[] = "BugCon26 dev master (public)";

namespace {

constexpr const char *TAG = "identity";
constexpr uint8_t XCHG[] = {'X', 'C', 'H', 'G'};
constexpr uint8_t ALBQ[] = {'A', 'L', 'B', 'Q'};

uint8_t mac_[MAC_BYTES] = {};
uint8_t key_[KEY_BYTES] = {};
uint16_t badgeNo_ = 0;
bool provisioned_ = false;

void put16(uint8_t *p, uint16_t value) {
  p[0] = value & 0xFF;
  p[1] = value >> 8;
}

void put32(uint8_t *p, uint32_t value) {
  put16(p, value & 0xFFFF);
  put16(p + 2, value >> 16);
}

// HMAC-SHA256 completo (32 B); en ceros si mbedTLS falla.
void hmac(const void *key, size_t keyLength, const uint8_t *data, size_t length,
          uint8_t *out) {
  if (mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
                      static_cast<const uint8_t *>(key), keyLength, data,
                      length, out) != 0) {
    memset(out, 0, KEY_BYTES);
  }
}

bool sameBytes(const uint8_t *a, const uint8_t *b, size_t length) {
  uint8_t diff = 0;
  for (size_t i = 0; i < length; ++i) {
    diff |= a[i] ^ b[i];
  }
  return diff == 0;
}

bool validKey(const uint8_t *key) {
  bool allZero = true;
  bool allOnes = true;
  for (size_t i = 0; i < KEY_BYTES; ++i) {
    allZero &= key[i] == 0x00;
    allOnes &= key[i] == 0xFF;
  }
  return !allZero && !allOnes;
}

bool valid(const Record &r) {
  return r.version == RECORD_VERSION && r.badgeNo != 0 && validKey(r.key);
}

void useDev(uint16_t badgeNo) {
  provisioned_ = false;
  badgeNo_ = badgeNo;
  devKey(badgeNo, key_);
}

} // namespace

bool init() {
  const bool macOk = esp_read_mac(mac_, ESP_MAC_WIFI_STA) == ESP_OK;
  Record stored = {};
  if (storage::getBlob(cfg::identity::NVS_KEY, &stored, sizeof(stored)) &&
      valid(stored)) {
    provisioned_ = true;
    badgeNo_ = stored.badgeNo;
    memcpy(key_, stored.key, KEY_BYTES);
  } else {
    useDev(0);
  }
  memset(&stored, 0, sizeof(stored));
  LOG_I(TAG, "%s, dorsal %u, clave %08lX",
        provisioned_ ? "provisionado" : "sin provisionar (desarrollo)",
        badgeNo_, static_cast<unsigned long>(keyId()));
  return macOk;
}

bool provisioned() { return provisioned_; }

uint16_t badgeNo() { return badgeNo_; }

bool setDevBadgeNo(uint16_t badgeNo) {
  if (provisioned_) {
    return false;
  }
  useDev(badgeNo);
  return true;
}

bool provision(uint16_t badgeNo, const uint8_t *key) {
  Record record = {};
  record.version = RECORD_VERSION;
  record.badgeNo = badgeNo;
  memcpy(record.key, key, KEY_BYTES);
  const bool ok = valid(record) && storage::setBlob(cfg::identity::NVS_KEY,
                                                    &record, sizeof(record));
  if (ok) {
    provisioned_ = true;
    badgeNo_ = badgeNo;
    memcpy(key_, key, KEY_BYTES);
    LOG_I(TAG, "provisionado: dorsal %u, clave %08lX", badgeNo_,
          static_cast<unsigned long>(keyId()));
  }
  memset(&record, 0, sizeof(record));
  return ok;
}

bool clear() {
  Record unused = {};
  if (storage::getBlob(cfg::identity::NVS_KEY, &unused, sizeof(unused)) &&
      !storage::eraseKey(cfg::identity::NVS_KEY)) {
    return false;
  }
  useDev(0);
  return true;
}

const uint8_t *key() { return key_; }

uint32_t keyId() {
  uint8_t digest[32];
  mbedtls_sha256(key_, KEY_BYTES, digest, 0);
  return static_cast<uint32_t>(digest[0]) << 24 | digest[1] << 16 |
         digest[2] << 8 | digest[3];
}

const uint8_t *mac() { return mac_; }

void signCard(void *card) {
  cardSig(key_, card, static_cast<uint8_t *>(card) + SIGNED_BYTES);
}

void token(uint16_t to, uint32_t nonce, uint8_t *out) {
  tokenWith(key_, badgeNo_, to, nonce, out);
}

void deriveKey(const void *master, size_t masterLength, const uint8_t *mac,
               uint16_t badgeNo, uint8_t *out) {
  uint8_t data[MAC_BYTES + 2];
  memcpy(data, mac, MAC_BYTES);
  put16(data + MAC_BYTES, badgeNo);
  hmac(master, masterLength, data, sizeof(data), out);
}

void devKey(uint16_t badgeNo, uint8_t *out) {
  deriveKey(DEV_MASTER, strlen(DEV_MASTER), mac_, badgeNo, out);
}

void cardSig(const uint8_t *key, const void *card, uint8_t *sig) {
  uint8_t digest[32];
  hmac(key, KEY_BYTES, static_cast<const uint8_t *>(card), SIGNED_BYTES,
       digest);
  memcpy(sig, digest, SIG_BYTES);
}

void tokenWith(const uint8_t *key, uint16_t from, uint16_t to, uint32_t nonce,
               uint8_t *out) {
  uint8_t data[sizeof(XCHG) + 2 + 2 + 4];
  memcpy(data, XCHG, sizeof(XCHG));
  put16(data + 4, from);
  put16(data + 6, to);
  put32(data + 8, nonce);
  uint8_t digest[32];
  hmac(key, KEY_BYTES, data, sizeof(data), digest);
  memcpy(out, digest, TOKEN_BYTES);
}

void albumTag(const uint8_t *key, uint16_t badgeNo, const uint8_t *bitmap,
              uint8_t *out) {
  uint8_t data[sizeof(ALBQ) + 2 + cfg::album::BITMAP_BYTES];
  memcpy(data, ALBQ, sizeof(ALBQ));
  put16(data + 4, badgeNo);
  memcpy(data + 6, bitmap, cfg::album::BITMAP_BYTES);
  uint8_t digest[32];
  hmac(key, KEY_BYTES, data, sizeof(data), digest);
  memcpy(out, digest, TOKEN_BYTES);
}

bool verifyCard(const uint8_t *key, const void *card) {
  uint8_t expected[SIG_BYTES];
  cardSig(key, card, expected);
  return sameBytes(expected, static_cast<const uint8_t *>(card) + SIGNED_BYTES,
                   SIG_BYTES);
}

bool verifyToken(const uint8_t *key, uint16_t from, uint16_t to, uint32_t nonce,
                 const uint8_t *tok) {
  uint8_t expected[TOKEN_BYTES];
  tokenWith(key, from, to, nonce, expected);
  return sameBytes(expected, tok, TOKEN_BYTES);
}

bool selfTest() {
  // RFC 4231, caso 2.
  static const uint8_t RFC4231_2[32] = {
      0x5b, 0xdc, 0xc1, 0x46, 0xbf, 0x60, 0x75, 0x4e, 0x6a, 0x04, 0x24,
      0x26, 0x08, 0x95, 0x75, 0xc7, 0x5a, 0x00, 0x3f, 0x08, 0x9d, 0x27,
      0x39, 0x83, 0x9d, 0xec, 0x58, 0xb9, 0x64, 0xec, 0x38, 0x43};
  const char *data = "what do ya want for nothing?";
  uint8_t digest[32];
  hmac("Jefe", 4, reinterpret_cast<const uint8_t *>(data), strlen(data),
       digest);
  bool ok = memcmp(digest, RFC4231_2, sizeof(digest)) == 0;

  uint8_t card[SIGNED_BYTES + SIG_BYTES];
  for (size_t i = 0; i < sizeof(card); ++i) {
    card[i] = static_cast<uint8_t>(i * 37 + 1);
  }
  signCard(card);
  ok = ok && verifyCard(key_, card);
  card[4] ^= 0x01; // Otro nickname
  ok = ok && !verifyCard(key_, card);

  uint8_t tok[TOKEN_BYTES];
  token(42, 0x12345678, tok);
  ok = ok && verifyToken(key_, badgeNo_, 42, 0x12345678, tok) &&
       !verifyToken(key_, badgeNo_, 43, 0x12345678, tok) &&
       !verifyToken(key_, badgeNo_, 42, 0x12345679, tok);
  tok[0] ^= 0x80;
  ok = ok && !verifyToken(key_, badgeNo_, 42, 0x12345678, tok);
  return ok;
}

} // namespace identity
