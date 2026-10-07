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

uint8_t shownSlot = NONE;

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

} // namespace slots
