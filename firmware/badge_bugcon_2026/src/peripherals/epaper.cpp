/**
 * @file epaper.cpp
 * @brief Implementación del transporte SPI de la e-paper (comandos SSD16xx).
 */
#include "epaper.h"

#include <Arduino.h>
#include <SPI.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../drivers/shared_bus.h"
#include "../utils/log.h"

namespace epaper {
namespace {

constexpr const char *TAG = "epd";

// Comandos comunes de controladores SSD16xx. VERIFICAR con el panel real.
namespace cmd {
constexpr uint8_t DEEP_SLEEP = 0x10;
constexpr uint8_t SW_RESET = 0x12;
constexpr uint8_t MASTER_ACTIVATION = 0x20;
constexpr uint8_t UPDATE_CONTROL_2 = 0x22;
constexpr uint8_t WRITE_RAM_BW = 0x24;
} // namespace cmd

constexpr uint8_t UPDATE_FULL = 0xF7; // Secuencia completa de refresco
constexpr uint8_t DEEP_SLEEP_MODE1 = 0x01;
constexpr size_t CHUNK_BYTES = 64;
constexpr uint32_t BUSY_SETTLE_MS =
    10; // BUSY tarda en subir tras MASTER_ACTIVATION
constexpr uint32_t DIAG_AFTER_RESET_MS = 50; // Igual que el DBG del keychain

const SPISettings spiSettings(cfg::epaper::SPI_FREQ_HZ, MSBFIRST, SPI_MODE0);

bool refreshing = false;
uint32_t refreshStartMs = 0;

// Una transacción completa con el bus tomado. dc = LOW comando, HIGH datos.
bool transfer(uint8_t dc, const uint8_t *data, size_t length) {
  if (!shared_bus::acquire(shared_bus::Mode::SPI)) {
    return false;
  }
  SPI.beginTransaction(spiSettings);
  digitalWrite(cfg::pins::EPD_DC, dc);
  digitalWrite(cfg::pins::EPD_CS, LOW);
  SPI.writeBytes(data, length);
  digitalWrite(cfg::pins::EPD_CS, HIGH);
  SPI.endTransaction();
  shared_bus::release();
  return true;
}

// BUSY va directo a J4, sin resistencia externa (documento de conexiones).
// Con panel, el controlador lo maneja; si sigue a los pull internos, está
// flotando: no hay panel o el FPC está mal insertado.
bool busyFloating() {
  pinMode(cfg::pins::EPD_BUSY, INPUT_PULLUP);
  delay(1);
  const int up = digitalRead(cfg::pins::EPD_BUSY);
  pinMode(cfg::pins::EPD_BUSY, INPUT_PULLDOWN);
  delay(1);
  const int down = digitalRead(cfg::pins::EPD_BUSY);
  pinMode(cfg::pins::EPD_BUSY, INPUT);
  return up == HIGH && down == LOW;
}

} // namespace

bool init() {
  pinMode(cfg::pins::EPD_CS, OUTPUT);
  digitalWrite(cfg::pins::EPD_CS, HIGH);
  pinMode(cfg::pins::EPD_DC, OUTPUT);
  pinMode(cfg::pins::EPD_RST, OUTPUT);
  digitalWrite(cfg::pins::EPD_RST, HIGH);
  pinMode(cfg::pins::EPD_BUSY, INPUT);

  if (cfg::epaper::USE_POWER_PIN) {
    pinMode(cfg::pins::EPD_POWER, OUTPUT);
    digitalWrite(cfg::pins::EPD_POWER, HIGH);
    delay(cfg::epaper::RESET_PULSE_MS);
  }

  // Sin esto, un BUSY flotante se lee como "libre" y init() pasaría sin panel.
  if (busyFloating()) {
    LOG_E(TAG, "BUSY flotante: no hay panel conectado en J4");
    return false;
  }

  hardwareReset();
  if (!waitWhileBusy(cfg::epaper::BUSY_TIMEOUT_MS)) {
    LOG_E(TAG, "BUSY no se liberó tras el reset (¿panel conectado?)");
    return false;
  }
  if (!sendCommand(cmd::SW_RESET) ||
      !waitWhileBusy(cfg::epaper::BUSY_TIMEOUT_MS)) {
    LOG_E(TAG, "fallo en SW reset");
    return false;
  }

  // TODO(panel): secuencia de init propia del panel (driver output control,
  // data entry mode, ventana de RAM, borde, sensor de temperatura...).

  LOG_I(TAG, "e-paper lista (%ux%u)", cfg::epaper::WIDTH, cfg::epaper::HEIGHT);
  return true;
}

void hardwareReset() {
  digitalWrite(cfg::pins::EPD_RST, LOW);
  delay(cfg::epaper::RESET_PULSE_MS);
  digitalWrite(cfg::pins::EPD_RST, HIGH);
  delay(cfg::epaper::RESET_PULSE_MS);
}

bool isBusy() {
  return digitalRead(cfg::pins::EPD_BUSY) == cfg::epaper::BUSY_ACTIVE_LEVEL;
}

bool waitWhileBusy(uint32_t timeoutMs) {
  const uint32_t start = millis();
  while (isBusy()) {
    if (millis() - start >= timeoutMs) {
      return false;
    }
    delay(1);
  }
  return true;
}

bool sendCommand(uint8_t command, const uint8_t *data, size_t length) {
  if (!transfer(LOW, &command, 1)) {
    return false;
  }
  return length == 0 || sendData(data, length);
}

bool sendData(const uint8_t *data, size_t length) {
  return transfer(HIGH, data, length);
}

bool writeFrame(const uint8_t *frame, size_t length) {
  return sendCommand(cmd::WRITE_RAM_BW, frame, length);
}

bool clear() {
  // Se envía por bloques para no reservar un framebuffer completo en RAM.
  uint8_t white[CHUNK_BYTES];
  memset(white, 0xFF, sizeof(white));

  if (!sendCommand(cmd::WRITE_RAM_BW)) {
    return false;
  }
  size_t remaining = frameSize(cfg::epaper::WIDTH, cfg::epaper::HEIGHT);
  while (remaining > 0) {
    const size_t chunk = min(remaining, sizeof(white));
    if (!sendData(white, chunk)) {
      return false;
    }
    remaining -= chunk;
  }
  return true;
}

bool startRefresh() {
  if (refreshing) {
    return false;
  }
  if (!sendCommand(cmd::UPDATE_CONTROL_2, &UPDATE_FULL, 1) ||
      !sendCommand(cmd::MASTER_ACTIVATION)) {
    return false;
  }
  refreshing = true;
  refreshStartMs = millis();
  return true;
}

void update() {
  if (!refreshing) {
    return;
  }
  const uint32_t elapsed = millis() - refreshStartMs;
  if (elapsed < BUSY_SETTLE_MS) {
    return;
  }
  if (!isBusy()) {
    refreshing = false;
    event_bus::publish(EventType::DisplayRefreshDone, 0, elapsed);
  } else if (elapsed >= cfg::epaper::BUSY_TIMEOUT_MS) {
    refreshing = false;
    LOG_E(TAG, "timeout en refresco");
  }
}

bool sleep() { return sendCommand(cmd::DEEP_SLEEP, &DEEP_SLEEP_MODE1, 1); }

BusyDiag diagnoseBusy() {
  BusyDiag diag;
  diag.idle = digitalRead(cfg::pins::EPD_BUSY);
  diag.floating = busyFloating();
  hardwareReset();
  delay(DIAG_AFTER_RESET_MS);
  diag.afterReset = digitalRead(cfg::pins::EPD_BUSY);
  return diag;
}

} // namespace epaper
