/**
 * @file card.cpp
 * @brief Estampa propia en card.bin y catálogo provisional.
 */
#include "card.h"

#include <Arduino.h>
#include <esp_mac.h>
#include <string.h>

#include "../utils/log.h"
#include "identity.h"
#include "storage.h"

namespace card {
namespace {

constexpr const char *TAG = "card";
constexpr const char *FILE_NAME = "card.bin";
constexpr uint16_t FILE_VERSION = 1; // Formato del registro en storage

// PROVISIONAL hasta que los organizadores definan el catálogo (F0.8). El
// índice viaja en la estampa: una vez repartidos los badges no se reordena,
// solo se agrega al final. La web (F6.1) usa la misma tabla.
const char *const TEAMS[] = {"Red Team", "Blue Team", "Purple Team", "Hardware",
                             "AppSec",   "OSINT",     "Forense",     "Cripto"};
const char *const POSITIONS[] = {"Portero", "Defensa", "Medio", "Delantero",
                                 "Pentester"};
constexpr uint8_t TEAM_COUNT = sizeof(TEAMS) / sizeof(TEAMS[0]);
constexpr uint8_t POSITION_COUNT = sizeof(POSITIONS) / sizeof(POSITIONS[0]);
const char *const RARITIES[RARITY_COUNT] = {"Común", "Plata", "Oro"};
const char *const STATS[STAT_COUNT] = {"ATK", "DEF", "HAX", "SUE"};

Card current = {};

void setDefaults() {
  current = {};
  current.version = VERSION;
  current.type = ATTENDEE;
  current.team = NONE;
  current.position = NONE;
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char nick[NICK_BYTES + 1];
  snprintf(nick, sizeof(nick), "Jugador %02X%02X", mac[4], mac[5]);
  memcpy(current.nickname, nick, strlen(nick));
}

// Firma y guarda `next`; solo si se guardó pasa a ser la estampa actual.
bool commit(Card next) {
  identity::signCard(&next);
  if (!storage::save(FILE_NAME, FILE_VERSION, &next, sizeof(next))) {
    LOG_W(TAG, "no se pudo guardar %s", FILE_NAME);
    return false;
  }
  current = next;
  return true;
}

} // namespace

bool init() {
  setDefaults();
  if (!storage::mounted()) {
    syncIdentity();
    return false;
  }
  Card stored;
  uint16_t version = 0;
  const int32_t length =
      storage::load(FILE_NAME, version, &stored, sizeof(stored));
  if (length == static_cast<int32_t>(sizeof(stored)) &&
      version == FILE_VERSION && stored.version == VERSION) {
    current = stored;
  } else if (storage::exists(FILE_NAME)) {
    LOG_W(TAG, "%s inválido: estampa por omisión", FILE_NAME);
  }
  syncIdentity();
  return true;
}

const Card &get() { return current; }

void nickname(char *out, size_t size) {
  if (size == 0) {
    return;
  }
  const size_t length = strnlen(current.nickname, NICK_BYTES);
  const size_t copied = length < size - 1 ? length : size - 1;
  memcpy(out, current.nickname, copied);
  out[copied] = '\0';
}

bool setNickname(const char *text) {
  while (*text == ' ') {
    ++text;
  }
  size_t length = strlen(text);
  if (length > NICK_BYTES) {
    length = NICK_BYTES;
    // Si el primer byte que sobra continúa un carácter, ese carácter tampoco
    // cabe.
    while (length > 0 && (static_cast<uint8_t>(text[length]) & 0xC0) == 0x80) {
      --length;
    }
  }
  while (length > 0 && text[length - 1] == ' ') {
    --length;
  }
  if (length == 0) {
    return false;
  }
  for (size_t i = 0; i < length; ++i) {
    const uint8_t c = static_cast<uint8_t>(text[i]);
    if (c < ' ' || c == 0x7F) {
      return false;
    }
  }
  Card next = current;
  memset(next.nickname, 0, NICK_BYTES);
  memcpy(next.nickname, text, length);
  return commit(next);
}

bool setTeam(uint8_t team) {
  if (team >= TEAM_COUNT && team != NONE) {
    return false;
  }
  Card next = current;
  next.team = team;
  return commit(next);
}

bool setPosition(uint8_t position) {
  if (position >= POSITION_COUNT && position != NONE) {
    return false;
  }
  Card next = current;
  next.position = position;
  return commit(next);
}

bool setBadgeNo(uint16_t badgeNo) {
  const uint16_t previous = current.badgeNo;
  if (!identity::setDevBadgeNo(badgeNo)) {
    return false; // Provisionado: el dorsal es el de NVS
  }
  Card next = current;
  next.badgeNo = badgeNo;
  if (!commit(next)) {
    identity::setDevBadgeNo(previous);
    return false;
  }
  return true;
}

void syncIdentity() {
  Card next = current;
  if (identity::provisioned()) {
    next.badgeNo = identity::badgeNo();
  } else {
    identity::setDevBadgeNo(next.badgeNo);
  }
  // Solo el dorsal se guarda: la firma se rehace en cada arranque.
  if (next.badgeNo == current.badgeNo || !storage::mounted() || !commit(next)) {
    identity::signCard(&next);
    current = next; // Aunque no se haya guardado
  }
}

bool reset() {
  if (storage::exists(FILE_NAME) && !storage::remove(FILE_NAME)) {
    return false;
  }
  setDefaults();
  syncIdentity();
  return true;
}

uint8_t teamCount() { return TEAM_COUNT; }

const char *teamName(uint8_t team) {
  return team < TEAM_COUNT ? TEAMS[team] : nullptr;
}

uint8_t positionCount() { return POSITION_COUNT; }

const char *positionName(uint8_t position) {
  return position < POSITION_COUNT ? POSITIONS[position] : nullptr;
}

const char *rarityName(uint8_t rarity) {
  return rarity < RARITY_COUNT ? RARITIES[rarity] : nullptr;
}

const char *statName(uint8_t stat) {
  return stat < STAT_COUNT ? STATS[stat] : nullptr;
}

} // namespace card
