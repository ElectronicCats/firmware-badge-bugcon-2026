/**
 * @file card.cpp
 * @brief Estampa propia en card.bin y catálogo provisional.
 */
#include "card.h"

#include <Arduino.h>
#include <esp_mac.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../utils/log.h"
#include "identity.h"
#include "storage.h"

namespace card {
namespace {

constexpr const char *TAG = "card";
constexpr const char *FILE_NAME = "card.bin";
constexpr uint16_t FILE_VERSION = 1; // Formato del registro en storage
constexpr const char *AVATAR_FILE = "avatar.bin";
constexpr uint16_t AVATAR_VERSION = 1;

// Las villas del evento. El índice viaja en la estampa: una vez repartidos
// los badges no se reordena, solo se agrega al final. La web usa la misma
// tabla.
const char *const TEAMS[] = {"La villa del Hardware", "RF Village MX",
                             "Rookie Village",        "OT Village CDMX",
                             "PaySec LATAM",          "BugBounty",
                             "WoSEC México",          "APT",
                             "Nación Hacker",         "Live Hacking Villa"};

const char *const POSITIONS[] = {"Portero", "Defensa", "Medio", "Delantero",
                                 "Pentester"};
static_assert(sizeof(TEAMS) / sizeof(TEAMS[0]) == TEAM_COUNT,
              "card::TEAM_COUNT");
constexpr uint8_t POSITION_COUNT = sizeof(POSITIONS) / sizeof(POSITIONS[0]);
const char *const RARITIES[RARITY_COUNT] = {"Común", "Plata", "Oro"};
const char *const STATS[STAT_COUNT] = {"ATK", "DEF", "HAX", "SUE"};

Card current = {};

// "Jugador XXXX" con el fin de la MAC.
void defaultNick(char (&out)[NICK_BYTES + 1]) {
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(out, sizeof(out), "Jugador %02X%02X", mac[4], mac[5]);
}

void setDefaults() {
  current = {};
  current.version = VERSION;
  current.type = ATTENDEE;
  current.team = NONE;
  current.position = NONE;
  char nick[NICK_BYTES + 1];
  defaultNick(nick);
  memcpy(current.nickname, nick, strlen(nick));
}

void changed() { event_bus::publish(EventType::CardChanged); }

// Firma y guarda `next`; solo si se guardó pasa a ser la estampa actual.
bool commit(Card next) {
  next.flags = next.handle[0] != '\0' ? next.flags | FLAG_HANDLE
                                      : next.flags & ~FLAG_HANDLE;
  identity::signCard(&next);
  if (!storage::save(FILE_NAME, FILE_VERSION, &next, sizeof(next))) {
    LOG_W(TAG, "no se pudo guardar %s", FILE_NAME);
    return false;
  }
  current = next;
  changed();
  return true;
}

// Bytes de la secuencia UTF-8 que empieza en s[0] (de `length`); 0 si está
// mal formada o incompleta.
size_t utf8Sequence(const uint8_t *s, size_t length) {
  const size_t n = s[0] < 0x80                   ? 1
                   : s[0] >= 0xC2 && s[0] < 0xE0 ? 2
                   : s[0] >= 0xE0 && s[0] < 0xF0 ? 3
                   : s[0] >= 0xF0 && s[0] < 0xF5 ? 4
                                                 : 0;
  if (n == 0 || n > length) {
    return 0;
  }
  for (size_t i = 1; i < n; ++i) {
    if ((s[i] & 0xC0) != 0x80) {
      return 0;
    }
  }
  return n;
}

// Normaliza un texto de la estampa en `out` (`size` bytes, relleno con NUL):
// sin espacios en los extremos y recortado a `size` sin partir un carácter.
// false si trae caracteres de control o UTF-8 mal formado; puede quedar vacío.
bool cleanText(const char *text, size_t length, char *out, size_t size) {
  const auto *s = reinterpret_cast<const uint8_t *>(text);
  while (length > 0 && *s == ' ') {
    ++s;
    --length;
  }
  size_t kept = 0; // Lo que cabe en `size` sin partir un carácter
  for (size_t i = 0; i < length;) {
    const size_t n = utf8Sequence(s + i, length - i);
    if (n == 0 || s[i] < ' ' || s[i] == 0x7F) {
      return false;
    }
    i += n;
    if (i <= size) {
      kept = i;
    }
  }
  while (kept > 0 && s[kept - 1] == ' ') {
    --kept;
  }
  memset(out, 0, size);
  memcpy(out, s, kept);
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
  // Un corte entre guardar avatar.bin y card.bin deja la marca desfasada.
  current.flags = storage::exists(AVATAR_FILE) ? current.flags | FLAG_AVATAR
                                               : current.flags & ~FLAG_AVATAR;
  syncIdentity();
  return true;
}

const Card &get() { return current; }

bool defaultNickname() {
  char mine[NICK_BYTES + 1];
  char stock[NICK_BYTES + 1];
  nickname(mine, sizeof(mine));
  defaultNick(stock);
  return strcmp(mine, stock) == 0;
}

void nickname(char *out, size_t size) {
  if (size == 0) {
    return;
  }
  const size_t length = strnlen(current.nickname, NICK_BYTES);
  const size_t copied = length < size - 1 ? length : size - 1;
  memcpy(out, current.nickname, copied);
  out[copied] = '\0';
}

Edit setNickname(const char *text) {
  Card next = current;
  if (!cleanText(text, strlen(text), next.nickname, NICK_BYTES) ||
      next.nickname[0] == '\0') {
    return Edit::Nickname;
  }
  return commit(next) ? Edit::Ok : Edit::Flash;
}

Edit setFields(const void *fields) {
  Card in = {};
  memcpy(&in, fields, offsetof(Card, sig));
  if (in.version != VERSION) {
    return Edit::Version;
  }
  Card next = current;
  if (!cleanText(in.nickname, strnlen(in.nickname, NICK_BYTES), next.nickname,
                 NICK_BYTES) ||
      next.nickname[0] == '\0') {
    return Edit::Nickname;
  }
  if (in.team >= TEAM_COUNT && in.team != NONE) {
    return Edit::Team;
  }
  if (in.position >= POSITION_COUNT && in.position != NONE) {
    return Edit::Position;
  }
  uint16_t total = 0;
  for (uint8_t value : in.stats) {
    if (value > cfg::card::STAT_MAX) {
      return Edit::Stats;
    }
    total += value;
  }
  if (total > cfg::card::STAT_BUDGET) {
    return Edit::Stats;
  }
  if (!cleanText(in.handle, strnlen(in.handle, HANDLE_BYTES), next.handle,
                 HANDLE_BYTES)) {
    return Edit::Handle;
  }
  next.team = in.team;
  next.position = in.position;
  memcpy(next.stats, in.stats, sizeof(next.stats));
  next.flags =
      (next.flags & ~FLAG_AVATAR_PRIVATE) | (in.flags & FLAG_AVATAR_PRIVATE);
  return commit(next) ? Edit::Ok : Edit::Flash;
}

const char *editReason(Edit result) {
  static const char *const REASONS[] = {nullptr,     "badver", "badnick",
                                        "badteam",   "badpos", "badstats",
                                        "badhandle", "flash"};
  static_assert(sizeof(REASONS) / sizeof(REASONS[0]) ==
                    static_cast<size_t>(Edit::Flash) + 1,
                "un motivo por cada Edit");
  return REASONS[static_cast<uint8_t>(result)];
}

bool setAvatar(const uint8_t *image) {
  if (!storage::save(AVATAR_FILE, AVATAR_VERSION, image,
                     cfg::card::AVATAR_BYTES)) {
    LOG_W(TAG, "no se pudo guardar %s", AVATAR_FILE);
    return false;
  }
  if (current.flags & FLAG_AVATAR) {
    changed(); // La marca ya estaba: la estampa firmada no cambia
    return true;
  }
  Card next = current;
  next.flags |= FLAG_AVATAR;
  return commit(next);
}

bool avatar(uint8_t *image) {
  uint16_t version = 0;
  return storage::load(AVATAR_FILE, version, image, cfg::card::AVATAR_BYTES) ==
             static_cast<int32_t>(cfg::card::AVATAR_BYTES) &&
         version == AVATAR_VERSION;
}

bool avatarShared() { return !(current.flags & FLAG_AVATAR_PRIVATE); }

bool setAvatarShared(bool shared) {
  if (shared == avatarShared()) {
    return true;
  }
  Card next = current;
  next.flags ^= FLAG_AVATAR_PRIVATE;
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
    // Mismo dorsal con otra clave (provisión): la firma cambió y quien firma
    // con mi clave (services/specials) se entera.
    const bool resigned = memcmp(next.sig, current.sig, sizeof(next.sig)) != 0;
    current = next; // Aunque no se haya guardado
    if (resigned) {
      changed();
    }
  }
}

bool reset() {
  for (const char *name : {FILE_NAME, AVATAR_FILE}) {
    if (storage::exists(name) && !storage::remove(name)) {
      return false;
    }
  }
  setDefaults();
  syncIdentity();
  changed();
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
