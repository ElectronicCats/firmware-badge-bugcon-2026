/**
 * @file slots.cpp
 * @brief Imágenes del gafete/marco en LittleFS (slotN.bin).
 */
#include "slots.h"

#include <stdio.h>

#include "../config/badge_config.h"
#include "storage.h"

namespace slots {
namespace {

constexpr uint16_t FILE_VERSION = 1; // Formato del registro en storage

constexpr const char *HOME_FILE = "home.bin";

uint8_t shownSlot = NONE;
uint8_t homeSlot = NONE;
bool homeRead = false; // homeSlot ya se leyó de HOME_FILE

// "slot0.bin"... false si n no es un slot.
bool fileName(uint8_t n, char (&name)[12]) {
  return n < cfg::slots::COUNT &&
         snprintf(name, sizeof(name), "slot%u.bin", n) > 0;
}

} // namespace

bool save(uint8_t n, const uint8_t *image) {
  char name[12];
  return fileName(n, name) &&
         storage::save(name, FILE_VERSION, image, cfg::slots::BYTES);
}

bool remove(uint8_t n) {
  char name[12];
  return fileName(n, name) && (!storage::exists(name) || storage::remove(name));
}

bool load(uint8_t n, uint8_t *image) {
  char name[12];
  uint16_t version = 0;
  return fileName(n, name) &&
         storage::load(name, version, image, cfg::slots::BYTES) ==
             static_cast<int32_t>(cfg::slots::BYTES);
}

bool exists(uint8_t n) {
  char name[12];
  return fileName(n, name) && storage::exists(name);
}

uint8_t shown() { return shownSlot; }

void setShown(uint8_t n) { shownSlot = n; }

uint8_t home() {
  if (!homeRead) {
    homeRead = true;
    uint16_t version = 0;
    uint8_t n = NONE;
    if (storage::load(HOME_FILE, version, &n, sizeof(n)) ==
            static_cast<int32_t>(sizeof(n)) &&
        n < cfg::slots::COUNT) {
      homeSlot = n;
    }
  }
  return homeSlot;
}

bool setHome(uint8_t n) {
  if (n != NONE && n >= cfg::slots::COUNT) {
    return false;
  }
  const bool ok = n == NONE ? (!storage::exists(HOME_FILE) ||
                               storage::remove(HOME_FILE))
                            : storage::save(HOME_FILE, FILE_VERSION, &n,
                                            sizeof(n));
  if (ok) {
    homeSlot = n;
    homeRead = true;
  }
  return ok;
}

uint8_t active() {
  const uint8_t n = home();
  return n != NONE && exists(n) ? n : NONE;
}

uint8_t next(uint8_t from, int step) {
  // Posición 0 = la plantilla, k = el slot k - 1. La plantilla siempre está,
  // así que el ciclo termina.
  constexpr int SPAN = cfg::slots::COUNT + 1;
  int pos = from < cfg::slots::COUNT ? from + 1 : 0;
  for (int i = 0; i < SPAN; ++i) {
    pos = (pos + (step < 0 ? SPAN - 1 : 1)) % SPAN;
    if (pos == 0) {
      return NONE;
    }
    if (exists(pos - 1)) {
      return pos - 1;
    }
  }
  return NONE;
}

} // namespace slots
