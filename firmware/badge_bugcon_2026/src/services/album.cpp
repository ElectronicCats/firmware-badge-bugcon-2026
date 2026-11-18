/**
 * @file album.cpp
 * @brief Álbum en album.bin, índices en RAM y alta desde el intercambio IR.
 */
#include "album.h"

#include <Arduino.h>
#include <algorithm>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../utils/log.h"
#include "album_avatars.h"
#include "identity.h"
#include "ir_link.h"
#include "storage.h"

namespace album {
namespace {

constexpr const char *TAG = "album";
constexpr const char *FILE_NAME = "album.bin";
constexpr uint16_t FILE_VERSION = 1; // Formato del registro en storage
constexpr size_t CAPACITY = cfg::album::CAPACITY;

static_assert(TOKEN_BYTES == ir_session::TOKEN_BYTES,
              "el token del álbum es el del intercambio");

Entry entries[CAPACITY]; // En orden de llegada, como en album.bin
size_t entryCount = 0;
uint16_t nextOrder = 1;
Result last = Result::None;

// Índices (posiciones en entries[]), se rehacen al consultar tras un cambio.
uint16_t byNumber[CAPACITY]; // Por (tipo, número): primero los asistentes
uint16_t byTeam[CAPACITY];   // Asistentes por (villa, dorsal)
size_t attendeeCount = 0;    // Los primeros attendeeCount de byNumber
bool indexDirty = true;
Stats counters = {};

// Selecciones fuera del catálogo (firmware más nuevo) van con "sin villa".
uint8_t teamKey(uint8_t team) {
  return team < card::teamCount() ? team : card::NONE;
}

bool numberLess(uint16_t a, uint16_t b) {
  const card::Card &x = entries[a].card;
  const card::Card &y = entries[b].card;
  return x.type != y.type ? x.type < y.type : x.badgeNo < y.badgeNo;
}

bool teamLess(uint16_t a, uint16_t b) {
  const uint8_t x = teamKey(entries[a].card.team);
  const uint8_t y = teamKey(entries[b].card.team);
  return x != y ? x < y : entries[a].card.badgeNo < entries[b].card.badgeNo;
}

void rebuild() {
  if (!indexDirty) {
    return;
  }
  indexDirty = false;
  const Stats saved = counters;
  counters = {};
  counters.lastSaveMs = saved.lastSaveMs;
  counters.maxSaveMs = saved.maxSaveMs;
  counters.total = entryCount;
  counters.bytes = entryCount * sizeof(Entry);

  for (size_t i = 0; i < entryCount; ++i) {
    byNumber[i] = i;
    const card::Card &c = entries[i].card;
    ++counters.rarity[c.rarity < card::RARITY_COUNT ? c.rarity : 0];
    if (c.type == card::ATTENDEE) {
      ++counters.attendees;
      counters.outOfRange += c.badgeNo > cfg::album::ATTENDEES;
    } else if (c.type == card::CHALLENGE) {
      ++counters.challenges;
    } else {
      ++counters.specials;
    }
  }
  std::sort(byNumber, byNumber + entryCount, numberLess);
  attendeeCount = counters.attendees;
  memcpy(byTeam, byNumber, attendeeCount * sizeof(byTeam[0]));
  std::sort(byTeam, byTeam + attendeeCount, teamLess);
}

// Rango [first, last) de byTeam con la villa `team`.
void teamRange(uint8_t team, size_t &first, size_t &end) {
  rebuild();
  const uint8_t key = teamKey(team);
  const uint16_t *begin = byTeam;
  const uint16_t *finish = byTeam + attendeeCount;
  const uint16_t *lo =
      std::lower_bound(begin, finish, key, [](uint16_t i, uint8_t k) {
        return teamKey(entries[i].card.team) < k;
      });
  const uint16_t *hi =
      std::upper_bound(lo, finish, key, [](uint8_t k, uint16_t i) {
        return k < teamKey(entries[i].card.team);
      });
  first = lo - begin;
  end = hi - begin;
}

bool valid(const card::Card &c) {
  return c.version == card::VERSION && c.type <= card::SPECIAL &&
         c.rarity < card::RARITY_COUNT && c.badgeNo != 0 &&
         c.nickname[0] != '\0' &&
         // La mía no se pega: ya está en su hueco (collected()).
         !(c.type == card::ATTENDEE && c.badgeNo == card::get().badgeNo);
}

// Base32 de RFC 4648 sin relleno: letras y 2-7, todo alfanumérico del QR.
// Escribe el '\0' y devuelve los caracteres.
size_t base32(const uint8_t *data, size_t length, char *out) {
  static const char ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
  size_t n = 0;
  uint32_t buffer = 0;
  int bits = 0;
  for (size_t i = 0; i < length; ++i) {
    buffer = buffer << 8 | data[i];
    for (bits += 8; bits >= 5; bits -= 5) {
      out[n++] = ALPHABET[(buffer >> (bits - 5)) & 31];
    }
  }
  if (bits > 0) {
    out[n++] = ALPHABET[(buffer << (5 - bits)) & 31];
  }
  out[n] = '\0';
  return n;
}

bool isZero(const uint8_t *data, size_t length) {
  for (size_t i = 0; i < length; ++i) {
    if (data[i] != 0) {
      return false;
    }
  }
  return true;
}

void setToken(Entry &e, const uint8_t *token, uint32_t nonce) {
  memcpy(e.token, token, TOKEN_BYTES);
  for (size_t i = 0; i < sizeof(e.nonce); ++i) {
    e.nonce[i] = nonce >> (8 * i);
  }
}

Result addEntry(const card::Card &c, const uint8_t *token, uint32_t nonce,
                bool persist) {
  // La firma y el token no se verifican aquí (son de la clave del otro): se
  // guardan para tools/verify_album.py.
  if (!valid(c)) {
    return Result::Invalid;
  }
  Entry *existing = const_cast<Entry *>(find(c.type, c.badgeNo));
  if (existing != nullptr) {
    Entry next = *existing;
    next.card = c;
    // Se conserva el primer token (con su nonce); uno en ceros (de una versión
    // anterior del firmware) se completa.
    if (token != nullptr && isZero(next.token, TOKEN_BYTES)) {
      setToken(next, token, nonce);
    }
    if (memcmp(&next, existing, sizeof(Entry)) == 0) {
      return Result::Duplicate;
    }
    const Entry previous = *existing;
    *existing = next;
    indexDirty = true; // Pudo cambiar de villa
    if (persist && !save()) {
      *existing = previous;
      return Result::Failed;
    }
    return Result::Updated;
  }

  if (entryCount >= CAPACITY) {
    return Result::Full;
  }
  Entry &entry = entries[entryCount];
  entry = {};
  entry.card = c;
  if (token != nullptr) {
    setToken(entry, token, nonce);
  }
  entry.order = nextOrder++;
  ++entryCount;
  indexDirty = true;
  if (persist && !save()) {
    --entryCount;
    --nextOrder;
    return Result::Failed;
  }
  return Result::Added;
}

void onLinkChanged(const Event &event, void *) {
  if (static_cast<ir_session::Result>(event.value) != ir_session::Result::Ok) {
    return;
  }
  const ir_session::Peer &peer = ir_link::peer();
  // Por IR solo viajan estampas de asistente: las especiales las genera
  // cada badge para sí (services/specials).
  const Result result = peer.card.type == card::ATTENDEE
                            ? add(peer.card, peer.token, peer.localNonce)
                            : (last = Result::Invalid);
  LOG_I(TAG, "#%u por IR: %s (%u/%u)", peer.card.badgeNo, resultName(result),
        collected(), cfg::album::ATTENDEES);
}

} // namespace

const char *resultName(Result result) {
  switch (result) {
  case Result::Added:
    return "nueva";
  case Result::Updated:
    return "repetida (actualizada)";
  case Result::Duplicate:
    return "repetida";
  case Result::Invalid:
    return "no válida";
  case Result::Full:
    return "álbum lleno";
  case Result::Failed:
    return "no se pudo guardar";
  default:
    return "-";
  }
}

bool init() {
  const bool subscribed =
      event_bus::subscribe(EventType::IrLinkChanged, onLinkChanged);
  if (!storage::mounted()) {
    return false;
  }
  uint16_t version = 0;
  const int32_t length =
      storage::load(FILE_NAME, version, entries, sizeof(entries));
  if (length >= 0 && version == FILE_VERSION && length % sizeof(Entry) == 0) {
    entryCount = length / sizeof(Entry);
  } else if (storage::exists(FILE_NAME)) {
    // Con el guardado atómico no debería pasar; el siguiente alta lo reemplaza.
    LOG_W(TAG, "%s inválido: álbum vacío", FILE_NAME);
  }
  for (size_t i = 0; i < entryCount; ++i) {
    nextOrder = max<uint16_t>(nextOrder, entries[i].order + 1);
  }
  indexDirty = true;
  LOG_I(TAG, "%u estampas", static_cast<unsigned>(entryCount));
  album_avatars::init();
  return subscribed;
}

Result add(const card::Card &c, const uint8_t *token, uint32_t nonce,
           bool persist) {
  last = addEntry(c, token, nonce, persist);
  return last;
}

bool save() {
  const uint32_t begin = millis();
  const bool ok = storage::save(FILE_NAME, FILE_VERSION, entries,
                                entryCount * sizeof(Entry));
  counters.lastSaveMs = millis() - begin;
  counters.maxSaveMs = max(counters.maxSaveMs, counters.lastSaveMs);
  if (ok) {
    event_bus::publish(EventType::AlbumChanged, 0, entryCount);
  } else {
    LOG_W(TAG, "no se pudo guardar %s", FILE_NAME);
  }
  return ok;
}

bool clear() {
  // Los avatares primero: sin album.bin sus lugares no corresponden a nadie.
  if (!album_avatars::clear() ||
      (storage::exists(FILE_NAME) && !storage::remove(FILE_NAME))) {
    return false;
  }
  entryCount = 0;
  nextOrder = 1;
  last = Result::None;
  indexDirty = true;
  return true;
}

Result lastResult() { return last; }

const Entry *find(uint8_t type, uint16_t number) {
  rebuild();
  size_t lo = 0;
  size_t hi = entryCount;
  while (lo < hi) {
    const size_t mid = (lo + hi) / 2;
    const card::Card &c = entries[byNumber[mid]].card;
    if (c.type < type || (c.type == type && c.badgeNo < number)) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  if (lo < entryCount) {
    const Entry &e = entries[byNumber[lo]];
    if (e.card.type == type && e.card.badgeNo == number) {
      return &e;
    }
  }
  return nullptr;
}

size_t count() { return entryCount; }

const Entry *at(size_t index) {
  return index < entryCount ? &entries[index] : nullptr;
}

size_t teamCount(uint8_t team) {
  size_t first = 0;
  size_t end = 0;
  teamRange(team, first, end);
  return end - first;
}

const Entry *teamAt(uint8_t team, size_t index) {
  size_t first = 0;
  size_t end = 0;
  teamRange(team, first, end);
  return index < end - first ? &entries[byTeam[first + index]] : nullptr;
}

size_t specialCount() {
  rebuild();
  return entryCount - attendeeCount;
}

const Entry *specialAt(size_t index) {
  return index < specialCount() ? &entries[byNumber[attendeeCount + index]]
                                : nullptr;
}

uint16_t collected() {
  rebuild();
  uint16_t filled = counters.attendees - counters.outOfRange;
  const uint16_t mine = card::get().badgeNo;
  if (mine >= 1 && mine <= cfg::album::ATTENDEES &&
      find(card::ATTENDEE, mine) == nullptr) {
    ++filled;
  }
  return filled;
}

void bitmap(uint8_t *out) {
  memset(out, 0, cfg::album::BITMAP_BYTES);
  auto set = [out](uint16_t no) {
    if (no >= 1 && no <= cfg::album::ATTENDEES) {
      out[(no - 1) / 8] |= 0x80 >> ((no - 1) % 8);
    }
  };
  for (size_t i = 0; i < entryCount; ++i) {
    if (entries[i].card.type == card::ATTENDEE) {
      set(entries[i].card.badgeNo);
    }
  }
  set(card::get().badgeNo);
}

void qrText(char *out) {
  uint8_t bits[cfg::album::BITMAP_BYTES];
  bitmap(bits);
  uint8_t tag[TOKEN_BYTES];
  const uint16_t no = card::get().badgeNo;
  identity::albumTag(identity::key(), no, bits, tag);
  char *p = out + sprintf(out, "%s%u/", cfg::album::QR_URL, no);
  p += base32(bits, sizeof(bits), p);
  *p++ = '/';
  base32(tag, sizeof(tag), p);
}

Stats stats() {
  rebuild();
  return counters;
}

} // namespace album
