/**
 * @file ir_remote.cpp
 * @brief Archivos de las marcas y botones del control remoto universal.
 */
#include "ir_remote.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ir_protocol.h"
#include "storage.h"

namespace ir_remote {
namespace {

// Botón: versión 1 = los tiempos en crudo (como el antiguo remote<n>.bin);
// versión 2 = Parsed, un código reconocido que se repite con tiempos limpios.
constexpr uint16_t RAW_VERSION = 1;
constexpr uint16_t PARSED_VERSION = 2;
struct Parsed {
  char protocol[12]; // Nombre de Flipper (ir_protocol::byName)
  uint32_t address;
  uint32_t command;
};
static_assert(cfg::remote::MAX_DURATIONS >= ir_protocol::MAX_ENCODED, "");
static_assert(sizeof(Parsed) <= cfg::remote::MAX_DURATIONS * 2, "");
constexpr uint16_t BRANDS_VERSION = 1;
constexpr const char *BRANDS_FILE = "remote.bin";
constexpr uint8_t USER = cfg::remote::USER_BRANDS;

// El índice es el número de la marca (sus archivos): solo agregar al final.
const char *const PRESETS[PRESET_BRANDS] = {
    "Samsung", "LG",      "Hisense",   "TCL",     "Sony", "Roku",
    "Sharp",   "Philips", "Panasonic", "Toshiba", "RCA",  "Vizio"};
const char *const BUTTON_NAMES[BUTTONS] = {
    "Encender", "Vol+",  "Vol-",   "Silencio",  "Canal+",    "Canal-",
    "Entrada",  "Menú",  "Arriba", "Abajo",     "Izquierda", "Derecha",
    "OK",       "Atrás", "Inicio", "Play/Pausa"};
// Los mismos botones con los nombres de Flipper Zero.
const char *const FLIPPER_NAMES[BUTTONS] = {
    "Power", "Vol_up", "Vol_dn", "Mute", "Ch_next", "Ch_prev",
    "Input", "Menu",   "Up",     "Down", "Left",    "Right",
    "Ok",    "Back",   "Home",   "Play"};

// remote.bin: los nombres de las marcas propias, NAME_BYTES cada uno sin
// terminador ("" = hueco libre).
char userNames[USER][NAME_BYTES + 1] = {};
bool loaded = false;

void loadNames() {
  if (loaded) {
    return;
  }
  loaded = true;
  char raw[USER][NAME_BYTES] = {};
  uint16_t version = 0;
  if (storage::load(BRANDS_FILE, version, raw, sizeof(raw)) !=
      static_cast<int32_t>(sizeof(raw))) {
    return; // Sin marcas propias (o de otro formato): todo libre
  }
  for (uint8_t i = 0; i < USER; ++i) {
    memcpy(userNames[i], raw[i], NAME_BYTES);
    userNames[i][NAME_BYTES] = '\0';
  }
}

bool saveNames() {
  char raw[USER][NAME_BYTES] = {};
  for (uint8_t i = 0; i < USER; ++i) {
    memcpy(raw[i], userNames[i], strlen(userNames[i]));
  }
  return storage::save(BRANDS_FILE, BRANDS_VERSION, raw, sizeof(raw));
}

void fileName(uint8_t brand, uint8_t button, char *out, size_t size) {
  snprintf(out, size, "ir%u_%u.bin", brand, button);
}

// `value` cabe en `bits` bits.
bool fits(uint32_t value, uint8_t bits) {
  return bits >= 32 || value >> bits == 0;
}

// La variante de `m` es un protocolo y su dirección y comando caben en sus
// bits.
bool valid(const ir_protocol::Message &m) {
  return m.variant != nullptr && m.variant != &ir_protocol::UNKNOWN &&
         !m.repeat && fits(m.address, m.variant->addressBits) &&
         fits(m.command, m.variant->commandBits);
}

bool saveMessage(const char *name, const ir_protocol::Message &m) {
  Parsed parsed = {};
  snprintf(parsed.protocol, sizeof(parsed.protocol), "%s", m.variant->name);
  parsed.address = m.address;
  parsed.command = m.command;
  return storage::save(name, PARSED_VERSION, &parsed, sizeof(parsed));
}

void collect(const char *name, void *ctx) {
  // "ir<marca>_<botón>.bin" exacto (no "ir3_2.bin.tmp"); sin sscanf, que
  // agrega ~20 KB de programa.
  if (strncmp(name, "ir", 2) != 0 || name[2] < '0' || name[2] > '9') {
    return;
  }
  char *end = nullptr;
  const unsigned long brand = strtoul(name + 2, &end, 10);
  if (*end != '_' || end[1] < '0' || end[1] > '9') {
    return;
  }
  const unsigned long button = strtoul(end + 1, &end, 10);
  if (strcmp(end, ".bin") == 0 && brand < BRANDS && button < BUTTONS) {
    static_cast<uint16_t *>(ctx)[brand] |= 1u << button;
  }
}

} // namespace

const char *brandName(uint8_t brand) {
  if (brand < PRESET_BRANDS) {
    return PRESETS[brand];
  }
  loadNames();
  return brand < BRANDS && userNames[brand - PRESET_BRANDS][0] != '\0'
             ? userNames[brand - PRESET_BRANDS]
             : nullptr;
}

bool isUserBrand(uint8_t brand) {
  return brand >= PRESET_BRANDS && brand < BRANDS;
}

const char *buttonName(uint8_t button) {
  return button < BUTTONS ? BUTTON_NAMES[button] : nullptr;
}

const char *flipperName(uint8_t button) {
  return button < BUTTONS ? FLIPPER_NAMES[button] : nullptr;
}

// Sin espacios al inicio ni al final (el teclado los deja escribir): deja
// `name` en el primer carácter y da su largo, o NAME_EMPTY / NAME_TAKEN.
// `self` no cuenta como repetida (renombrar con el mismo nombre).
static int checkName(const char *&name, size_t &length, int self) {
  while (*name == ' ') {
    ++name;
  }
  length = strlen(name);
  while (length > 0 && name[length - 1] == ' ') {
    --length;
  }
  if (length == 0 || length > NAME_BYTES) {
    return NAME_EMPTY;
  }
  for (uint8_t b = 0; b < BRANDS; ++b) {
    const char *other = brandName(b);
    if (b != self && other != nullptr && strlen(other) == length &&
        strncmp(other, name, length) == 0) {
      return NAME_TAKEN; // Dos "Samsung" en la lista no se distinguen
    }
  }
  return 0;
}

// Escribe el nombre en el hueco de `brand` y guarda remote.bin; si falla, el
// hueco se queda como estaba.
static int setName(uint8_t brand, const char *name, size_t length) {
  char *slot = userNames[brand - PRESET_BRANDS];
  char previous[NAME_BYTES + 1];
  strcpy(previous, slot);
  memcpy(slot, name, length);
  slot[length] = '\0';
  if (!saveNames()) {
    strcpy(slot, previous);
    return NAME_NOT_SAVED;
  }
  return brand;
}

int addBrand(const char *name) {
  size_t length = 0;
  const int error = checkName(name, length, -1);
  if (error < 0) {
    return error;
  }
  int free = -1;
  for (uint8_t b = PRESET_BRANDS; b < BRANDS && free < 0; ++b) {
    free = brandName(b) == nullptr ? b : -1;
  }
  if (free < 0) {
    return NAME_FULL;
  }
  // Botones que quedaron de una marca anterior en el hueco (remote.bin
  // perdido): la nueva empieza vacía.
  for (uint8_t b = 0; b < BUTTONS; ++b) {
    if (!erase(free, b)) {
      return NAME_NOT_SAVED;
    }
  }
  return setName(free, name, length);
}

int renameBrand(uint8_t brand, const char *name) {
  if (!isUserBrand(brand) || brandName(brand) == nullptr) {
    return NAME_NOT_SAVED;
  }
  size_t length = 0;
  const int error = checkName(name, length, brand);
  return error < 0 ? error : setName(brand, name, length);
}

bool removeBrand(uint8_t brand) {
  if (!isUserBrand(brand) || brandName(brand) == nullptr) {
    return false;
  }
  bool ok = true;
  for (uint8_t b = 0; b < BUTTONS; ++b) {
    ok = erase(brand, b) && ok;
  }
  // Si un botón no se borró, la marca se queda: si no, el hueco la heredaría.
  return ok && setName(brand, "", 0) >= 0;
}

bool save(uint8_t brand, uint8_t button, const uint16_t *durations, size_t n) {
  if (brandName(brand) == nullptr || button >= BUTTONS || n == 0 ||
      n % 2 == 0 || n > cfg::remote::MAX_DURATIONS || !hasRoom()) {
    return false;
  }
  char name[16];
  fileName(brand, button, name, sizeof(name));
  // Como Flipper: reconocido = protocolo, dirección y comando; si no, crudo.
  const ir_protocol::Message m = ir_protocol::decode(durations, n);
  if (m.variant != &ir_protocol::UNKNOWN && !m.repeat) {
    return saveMessage(name, m);
  }
  return storage::save(name, RAW_VERSION, durations, n * sizeof(durations[0]));
}

bool saveParsed(uint8_t brand, uint8_t button, const ir_protocol::Message &m) {
  if (brandName(brand) == nullptr || button >= BUTTONS || !valid(m) ||
      !hasRoom()) {
    return false;
  }
  char name[16];
  fileName(brand, button, name, sizeof(name));
  return saveMessage(name, m);
}

size_t load(uint8_t brand, uint8_t button, uint16_t *out, bool toggle,
            bool *parsed) {
  if (parsed != nullptr) {
    *parsed = false;
  }
  if (brand >= BRANDS || button >= BUTTONS) {
    return 0;
  }
  char name[16];
  fileName(brand, button, name, sizeof(name));
  uint16_t version = 0;
  const int32_t bytes = storage::load(
      name, version, out, cfg::remote::MAX_DURATIONS * sizeof(out[0]));
  if (version == PARSED_VERSION && bytes == sizeof(Parsed)) {
    Parsed p;
    memcpy(&p, out, sizeof(p));
    p.protocol[sizeof(p.protocol) - 1] = '\0';
    const ir_protocol::Variant *v = ir_protocol::byName(p.protocol);
    // Como Flipper (MessageIsInvalid): la dirección y el comando caben en los
    // bits de su protocolo; "Otro" no es un código.
    const ir_protocol::Message m = {v, p.address, p.command, false};
    const size_t n = valid(m) ? ir_protocol::encode(m, toggle, out) : 0;
    if (parsed != nullptr) {
      *parsed = n > 0;
    }
    return n;
  }
  // Un número impar de tiempos: empieza y termina con marca. Un tiempo en 0
  // no se transmite y descuadraría marcas y espacios.
  if (version != RAW_VERSION || bytes <= 0 || bytes % 4 != 2) {
    return 0;
  }
  for (int32_t i = 0; i < bytes / 2; ++i) {
    if (out[i] == 0) {
      return 0;
    }
  }
  return bytes / 2;
}

bool putRaw(uint8_t brand, uint8_t button, uint16_t version, const void *data,
            size_t n) {
  char name[16];
  fileName(brand, button, name, sizeof(name));
  return brand < BRANDS && button < BUTTONS &&
         storage::save(name, version, data, n);
}

bool erase(uint8_t brand, uint8_t button) {
  char name[16];
  fileName(brand, button, name, sizeof(name));
  return !storage::exists(name) || storage::remove(name);
}

void learned(uint16_t masks[BRANDS]) {
  memset(masks, 0, BRANDS * sizeof(masks[0]));
  storage::list(collect, masks);
}

bool hasRoom() {
  size_t total = 0;
  size_t used = 0;
  // Un botón de MAX_DURATIONS ocupa 2 KB + la cabecera: con el .tmp de la
  // escritura atómica, dos bloques de 4 KB a lo más.
  return storage::fsInfo(total, used) &&
         used + cfg::remote::FS_RESERVE_BYTES + 8192 <= total;
}

bool reset() {
  uint16_t masks[BRANDS];
  learned(masks);
  bool ok = true;
  for (uint8_t brand = 0; brand < BRANDS; ++brand) {
    for (uint8_t b = 0; b < BUTTONS; ++b) {
      if (masks[brand] & (1u << b)) {
        ok = erase(brand, b) && ok;
      }
    }
  }
  // Los 8 botones sin marca de la versión anterior (remote0…7.bin).
  char name[16];
  for (uint8_t i = 0; i < 8; ++i) {
    snprintf(name, sizeof(name), "remote%u.bin", i);
    ok = (!storage::exists(name) || storage::remove(name)) && ok;
  }
  loaded = true;
  memset(userNames, 0, sizeof(userNames));
  return (!storage::exists(BRANDS_FILE) || storage::remove(BRANDS_FILE)) && ok;
}

} // namespace ir_remote
