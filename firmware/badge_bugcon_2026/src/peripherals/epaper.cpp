/**
 * @file epaper.cpp
 * @brief Driver SPI del SSD1681 (e-paper 1.54" de 200×200).
 */
#include "epaper.h"

#include <Arduino.h>
#include <SPI.h>
#include <driver/gpio.h>
#include <esp_rom_crc.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../drivers/shared_bus.h"
#include "../utils/log.h"

namespace epaper {
namespace {

constexpr const char *TAG = "epd";

// Comandos del SSD1681 (datasheet de Solomon Systech).
namespace cmd {
constexpr uint8_t DRIVER_OUTPUT = 0x01;
constexpr uint8_t DEEP_SLEEP = 0x10;
constexpr uint8_t DATA_ENTRY = 0x11;
constexpr uint8_t SW_RESET = 0x12;
constexpr uint8_t TEMP_SENSOR = 0x18;
constexpr uint8_t MASTER_ACTIVATION = 0x20;
constexpr uint8_t UPDATE_CONTROL_2 = 0x22;
constexpr uint8_t WRITE_RAM_BW = 0x24;
constexpr uint8_t WRITE_RAM_RED = 0x26; // Referencia del refresco parcial
constexpr uint8_t BORDER = 0x3C;
constexpr uint8_t RAM_X_RANGE = 0x44;
constexpr uint8_t RAM_Y_RANGE = 0x45;
constexpr uint8_t RAM_X_COUNTER = 0x4E;
constexpr uint8_t RAM_Y_COUNTER = 0x4F;
} // namespace cmd

// Secuencias de 0x22: reloj y analógico on, temperatura, LUT, refresco y
// analógico/reloj off. Modo 1 = completo; modo 2 = parcial (solo cambia lo
// que difiere de la RAM 0x26). Las dos usan la LUT de OTP, como
// GxEPD2_154_D67 (0xF7 y 0xFC); el parcial lleva además el apagado (0x03)
// porque el panel duerme tras cada refresco. GxEPD2 midió en este
// panel 96 ms de encendido + 457 ms de parcial + 141 ms de apagado.
constexpr uint8_t UPDATE_FULL = 0xF7;
constexpr uint8_t UPDATE_PARTIAL = 0xFF;
constexpr uint8_t DATA_ENTRY_XY_INC = 0x03; // X+ y Y+, avanza en X: filas
constexpr uint8_t BORDER_WHITE = 0x05; // Sigue a la LUT del blanco (= GxEPD2)
constexpr uint8_t TEMP_INTERNAL = 0x80;
constexpr uint8_t DEEP_SLEEP_MODE1 = 0x01; // Conserva la RAM
constexpr uint8_t ROW_BYTES = (cfg::epaper::WIDTH + 7) / 8;
constexpr uint16_t LAST_ROW = cfg::epaper::HEIGHT - 1;
constexpr size_t FRAME_BYTES =
    frameSize(cfg::epaper::WIDTH, cfg::epaper::HEIGHT);
constexpr uint32_t BUSY_SETTLE_MS =
    10; // BUSY tarda en subir tras MASTER_ACTIVATION
constexpr uint32_t DIAG_AFTER_RESET_MS = 50; // Igual que el DBG del keychain

const SPISettings spiSettings(cfg::epaper::SPI_FREQ_HZ, MSBFIRST, SPI_MODE0);

bool present = false;
bool asleep = false;  // Deep sleep o reset sin configurar: requiere init()
bool needFull = true; // `onScreen` no es lo que está en pantalla
uint8_t partials = 0; // Refrescos parciales desde el último completo
bool refreshing = false;
bool refreshFull = false; // Tipo del refresco en curso (para las duraciones)
uint32_t refreshStartMs = 0;
bool ownFrame = false; // El refresco en curso es de show(): deja `onScreen`
// Lo que muestra el panel: referencia del parcial (RAM 0x26). El panel duerme
// tras cada refresco y show() la vuelve a cargar al despertarlo, así
// que no depende de que el SSD1681 conserve su RAM durante el reset.
uint8_t onScreen[FRAME_BYTES];

// CRC del cuadro en pantalla (0 = no se sabe). En la memoria RTC: tras un deep
// sleep del badge el panel sigue mostrándolo, así que el primer show()
// con el mismo cuadro no refresca.
RTC_DATA_ATTR uint32_t panelCrc = 0;
bool firstShow = true;

RTC_DATA_ATTR Stats stats_ = {}; // Sobreviven al deep sleep (PWR)

uint32_t crcOf(const uint8_t *frame) {
  return esp_rom_crc32_le(0, frame, FRAME_BYTES);
}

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

// Toda la RAM, desde la esquina superior izquierda.
bool writeRam(uint8_t command, const uint8_t *data, size_t length) {
  static const uint8_t origin[] = {0x00, 0x00};
  return sendCommand(cmd::RAM_X_COUNTER, origin, 1) &&
         sendCommand(cmd::RAM_Y_COUNTER, origin, 2) &&
         sendCommand(command, data, length);
}

bool refresh(uint8_t sequence) {
  if (refreshing) {
    return false;
  }
  if (!sendCommand(cmd::UPDATE_CONTROL_2, &sequence, 1) ||
      !sendCommand(cmd::MASTER_ACTIVATION)) {
    return false;
  }
  refreshing = true;
  refreshFull = sequence == UPDATE_FULL;
  refreshStartMs = millis();
  ++(refreshFull ? stats_.full : stats_.partial);
  return true;
}

// Métrica de salud: un panel o un cable de BUSY/RES# que falla se nota en la
// duración (lección del keychain).
void recordDuration(uint32_t ms) {
  uint32_t &last = refreshFull ? stats_.lastFullMs : stats_.lastPartialMs;
  uint32_t &peak = refreshFull ? stats_.maxFullMs : stats_.maxPartialMs;
  last = ms;
  peak = max(peak, ms);
}

bool initPanel() {
  // power::deepSleepNow() los retiene en alto durante el deep sleep.
  gpio_hold_dis(static_cast<gpio_num_t>(cfg::pins::EPD_CS));
  gpio_hold_dis(static_cast<gpio_num_t>(cfg::pins::EPD_RST));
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

  // 200 compuertas (filas) y la ventana de RAM del panel completo, recorrida
  // en el mismo orden que gfx::Framebuffer.
  const uint8_t driverOutput[] = {lowByte(LAST_ROW), highByte(LAST_ROW), 0x00};
  const uint8_t xRange[] = {0x00, ROW_BYTES - 1};
  const uint8_t yRange[] = {0x00, 0x00, lowByte(LAST_ROW), highByte(LAST_ROW)};
  if (!sendCommand(cmd::DRIVER_OUTPUT, driverOutput, sizeof(driverOutput)) ||
      !sendCommand(cmd::DATA_ENTRY, &DATA_ENTRY_XY_INC, 1) ||
      !sendCommand(cmd::RAM_X_RANGE, xRange, sizeof(xRange)) ||
      !sendCommand(cmd::RAM_Y_RANGE, yRange, sizeof(yRange)) ||
      !sendCommand(cmd::BORDER, &BORDER_WHITE, 1) ||
      !sendCommand(cmd::TEMP_SENSOR, &TEMP_INTERNAL, 1)) {
    LOG_E(TAG, "fallo SPI al configurar el panel");
    return false;
  }

  return true;
}

} // namespace

bool init() {
  refreshing = false;
  ownFrame = false;
  needFull = true;
  partials = 0;
  asleep = false;
  present = initPanel();
  if (present) {
    LOG_I(TAG, "e-paper lista (%ux%u)", cfg::epaper::WIDTH,
          cfg::epaper::HEIGHT);
  }
  return present;
}

bool isPresent() { return present; }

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
  return writeRam(cmd::WRITE_RAM_BW, frame, length);
}

bool startRefresh() {
  if (!refresh(UPDATE_FULL)) {
    return false;
  }
  panelCrc = 0;
  ownFrame = false; // Cuadro ajeno a show(): el siguiente show() es completo
  return true;
}

bool show(const uint8_t *frame, bool full) {
  if (!present || refreshing || frame == nullptr) {
    return false;
  }
  // Tras un deep sleep, el panel ya muestra este cuadro: solo se toma como
  // referencia del siguiente parcial, sin refrescar ni despertar el panel.
  const bool adopt = firstShow && esp_reset_reason() == ESP_RST_DEEPSLEEP &&
                     panelCrc != 0 && crcOf(frame) == panelCrc;
  firstShow = false;
  if (adopt) {
    LOG_I(TAG, "el panel ya muestra el cuadro: sin refresco");
    memcpy(onScreen, frame, FRAME_BYTES);
    needFull = false;
    partials = 0;
    return sleep(); // init() lo despertó al arrancar
  }
  // Despertar = reset y configuración (initPanel); la RAM 0x26 se recarga
  // abajo. Del parcial al completo también hace falta (secuencia de Good
  // Display): si no, el completo repite la imagen anterior.
  if (asleep) {
    if (!initPanel()) {
      return false;
    }
    asleep = false;
  }
  panelCrc = 0; // Mientras refresca, la pantalla no es ni uno ni otro
  full = full || needFull || partials >= cfg::epaper::PARTIALS_PER_FULL;
  if ((!full && !writeRam(cmd::WRITE_RAM_RED, onScreen, FRAME_BYTES)) ||
      !writeFrame(frame, FRAME_BYTES) ||
      !refresh(full ? UPDATE_FULL : UPDATE_PARTIAL)) {
    return false;
  }
  memcpy(onScreen, frame, FRAME_BYTES);
  ownFrame = true;
  partials = full ? 0 : partials + 1;
  return true;
}

bool busy() { return refreshing; }

uint8_t partialsSinceFull() { return partials; }

Stats stats() { return stats_; }

// Al terminar cada refresco el panel entra en deep sleep. Despertarlo
// (reset y configuración) le suma ~26 ms al siguiente show(), medido en el
// DevKit: un parcial pasa de ~20 a 46 ms antes de un refresco de ~640 ms.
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
    needFull = !ownFrame;
    panelCrc = ownFrame ? crcOf(onScreen) : 0;
    ownFrame = false;
    recordDuration(elapsed);
    sleep();
    event_bus::publish(EventType::DisplayRefreshDone, 0, elapsed);
  } else if (elapsed >= cfg::epaper::BUSY_TIMEOUT_MS) {
    refreshing = false;
    ownFrame = false;
    needFull = true;
    recordDuration(elapsed);
    ++stats_.timeouts;
    LOG_E(TAG, "timeout en refresco");
  }
}

bool sleep() {
  if (refreshing) { // Cortado: no se sabe qué quedó en pantalla
    refreshing = false;
    needFull = true;
  }
  ownFrame = false;
  if (asleep) {
    return true; // Dormido no atiende comandos: el reset lo despierta
  }
  asleep = true;
  return sendCommand(cmd::DEEP_SLEEP, &DEEP_SLEEP_MODE1, 1);
}

BusyDiag diagnoseBusy() {
  BusyDiag diag;
  diag.idle = digitalRead(cfg::pins::EPD_BUSY);
  diag.floating = busyFloating();
  hardwareReset();
  refreshing = false;
  ownFrame = false;
  asleep = true; // El reset borró la configuración
  delay(DIAG_AFTER_RESET_MS);
  diag.afterReset = digitalRead(cfg::pins::EPD_BUSY);
  return diag;
}

} // namespace epaper
