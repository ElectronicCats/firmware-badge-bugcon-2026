/**
 * @file album_avatars.cpp
 * @brief Cubetas de avatares en LittleFS e índice de CRC en RAM.
 */
#include "album_avatars.h"

#include <Arduino.h>
#include <memory>
#include <new>
#include <stdio.h>
#include <string.h>

#include "../utils/log.h"
#include "album.h"
#include "storage.h"

namespace album_avatars {
namespace {

constexpr const char *TAG = "avatars";
constexpr uint16_t FILE_VERSION = 1;
constexpr size_t CAPACITY = cfg::album::CAPACITY;

// Las cabeceras van juntas al principio: init() lee solo esos 92 B de cada
// cubeta (un peek) en lugar de los 12 KB.
struct Head {
  uint16_t badgeNo;
  uint16_t crc; // 0 = vacío
};
struct Bucket {
  Head head[SLOTS];
  uint8_t image[SLOTS][BYTES];
};
static_assert(sizeof(Head) == 4 && sizeof(Bucket) == SLOTS * (4 + BYTES),
              "la cubeta no debe tener relleno");
// Header de storage: 16 B. Tres bloques de 4 KiB.
static_assert(sizeof(Bucket) + 16 <= 3 * 4096 &&
                  sizeof(Bucket) + 16 > 2 * 4096 + SLOTS,
              "SLOTS debe llenar los 3 bloques de la cubeta");

uint16_t crcs[CAPACITY]; // Por order - 1; 0 = sin avatar
uint16_t avatars = 0;
Stats counters = {};

const char *fileName(size_t bucket, char *out, const char *suffix = "") {
  snprintf(out, 16, "av%u.bin%s", static_cast<unsigned>(bucket), suffix);
  return out;
}

// Lee la cubeta; si no existe o no es válida la deja vacía y devuelve false.
bool read(size_t bucket, Bucket &b) {
  char name[16];
  uint16_t version = 0;
  const int32_t length =
      storage::load(fileName(bucket, name), version, &b, sizeof(b));
  if (length == static_cast<int32_t>(sizeof(b)) && version == FILE_VERSION) {
    return true;
  }
  memset(&b, 0, sizeof(b));
  return false;
}

std::unique_ptr<Bucket> newBucket() {
  std::unique_ptr<Bucket> b(new (std::nothrow) Bucket);
  if (!b) {
    LOG_W(TAG, "sin memoria para una cubeta (%u B)",
          static_cast<unsigned>(sizeof(Bucket)));
  }
  return b;
}

// El asistente del álbum de ese dorsal, o nullptr.
const album::Entry *attendee(uint16_t badgeNo) {
  const album::Entry *e = album::find(card::ATTENDEE, badgeNo);
  return e != nullptr && e->order >= 1 && e->order <= CAPACITY ? e : nullptr;
}

} // namespace

const char *resultName(Result result) {
  switch (result) {
  case Result::Saved:
    return "guardado";
  case Result::Unchanged:
    return "ya lo tenía";
  case Result::NoStamp:
    return "sin estampa";
  default:
    return "no se pudo guardar";
  }
}

void init() {
  const uint32_t begin = millis();
  memset(crcs, 0, sizeof(crcs));
  avatars = 0;
  if (!storage::mounted()) {
    return;
  }
  // El álbum está en orden de llegada: cada cubeta se mira una vez y en orden.
  // Solo las cabeceras: la imagen se verifica cuando se lee (get()).
  Head head[SLOTS];
  size_t loaded = BUCKETS;
  char name[16];
  for (size_t i = 0; i < album::count(); ++i) {
    const album::Entry &e = *album::at(i);
    if (e.card.type != card::ATTENDEE || e.order < 1 || e.order > CAPACITY) {
      continue;
    }
    const size_t bucket = (e.order - 1) / SLOTS;
    if (bucket != loaded) {
      loaded = bucket;
      if (!storage::peek(fileName(bucket, name), 0, head, sizeof(head))) {
        memset(head, 0, sizeof(head));
      }
    }
    const Head &h = head[(e.order - 1) % SLOTS];
    if (h.crc != 0 && h.badgeNo == e.card.badgeNo) {
      crcs[e.order - 1] = h.crc;
      ++avatars;
    }
  }
  counters.initMs = millis() - begin;
  LOG_I(TAG, "%u avatares (%lu ms)", avatars,
        static_cast<unsigned long>(counters.initMs));
}

uint16_t crc(uint16_t badgeNo) {
  const album::Entry *e = attendee(badgeNo);
  return e != nullptr ? crcs[e->order - 1] : 0;
}

bool get(uint16_t badgeNo, uint8_t *out) {
  const album::Entry *e = attendee(badgeNo);
  if (e == nullptr || crcs[e->order - 1] == 0) {
    return false;
  }
  std::unique_ptr<Bucket> b = newBucket();
  if (!b || !read((e->order - 1) / SLOTS, *b)) {
    return false;
  }
  const size_t slot = (e->order - 1) % SLOTS;
  const Head &h = b->head[slot];
  if (h.badgeNo != badgeNo || h.crc != crcs[e->order - 1] ||
      ir_avatar::crcOf(b->image[slot]) != h.crc) {
    // Solo las cabeceras se miraron al arrancar: una imagen dañada se descarta
    // aquí y el siguiente avatar de ese dorsal la reemplaza.
    LOG_W(TAG, "avatar #%u dañado", badgeNo);
    crcs[e->order - 1] = 0;
    --avatars;
    return false;
  }
  memcpy(out, b->image[slot], BYTES);
  return true;
}

Result set(uint16_t badgeNo, const uint8_t *image) {
  const album::Entry *e = attendee(badgeNo);
  if (e == nullptr) {
    return Result::NoStamp;
  }
  const uint16_t checksum = ir_avatar::crcOf(image);
  uint16_t &indexed = crcs[e->order - 1];
  if (indexed == checksum) {
    return Result::Unchanged;
  }
  std::unique_ptr<Bucket> b = newBucket();
  if (!b) {
    return Result::Failed;
  }
  const size_t bucket = (e->order - 1) / SLOTS;
  read(bucket, *b); // Una cubeta dañada se reinicia (atómica: no debería)
  const size_t slot = (e->order - 1) % SLOTS;
  b->head[slot] = {badgeNo, checksum};
  memcpy(b->image[slot], image, BYTES);

  char name[16];
  const uint32_t begin = millis();
  if (!storage::save(fileName(bucket, name), FILE_VERSION, b.get(),
                     sizeof(Bucket))) {
    LOG_W(TAG, "no se pudo guardar %s", name);
    return Result::Failed;
  }
  counters.lastSaveMs = millis() - begin;
  counters.maxSaveMs = max(counters.maxSaveMs, counters.lastSaveMs);
  avatars += indexed == 0;
  indexed = checksum;
  return Result::Saved;
}

bool forEach(Visitor visit, void *context) {
  std::unique_ptr<Bucket> b = newBucket();
  if (!b) {
    return false;
  }
  for (size_t k = 0; k < BUCKETS; ++k) {
    if (!read(k, *b)) {
      continue;
    }
    for (size_t slot = 0; slot < SLOTS; ++slot) {
      const Head &h = b->head[slot];
      const size_t order = k * SLOTS + slot; // Posición en crcs[]
      if (order < CAPACITY && h.crc != 0 && crcs[order] == h.crc &&
          ir_avatar::crcOf(b->image[slot]) == h.crc &&
          !visit(h.badgeNo, h.crc, b->image[slot], context)) {
        return false;
      }
    }
  }
  return true;
}

uint16_t count() { return avatars; }

bool clear() {
  bool ok = true;
  char name[16];
  for (size_t k = 0; k < BUCKETS; ++k) {
    for (const char *suffix : {"", ".tmp"}) {
      fileName(k, name, suffix);
      ok = (!storage::exists(name) || storage::remove(name)) && ok;
    }
  }
  memset(crcs, 0, sizeof(crcs));
  avatars = 0;
  return ok;
}

Stats stats() {
  Stats s = counters;
  s.avatars = avatars;
  s.buckets = 0;
  for (size_t k = 0; k < BUCKETS; ++k) {
    bool any = false;
    for (size_t j = 0; j < SLOTS && k * SLOTS + j < CAPACITY; ++j) {
      any = any || crcs[k * SLOTS + j] != 0;
    }
    s.buckets += any;
  }
  return s;
}

} // namespace album_avatars
