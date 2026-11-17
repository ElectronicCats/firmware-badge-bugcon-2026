// SPDX-License-Identifier: GPL-3.0-or-later
//
// La secuencia de captura (registros, dueño de la SRAM, carriles y bits de
// control) sigue a ESPARGOS esp-sdr, main/targets/esp32s3/receiver.c, commit
// a8eaac1 (https://github.com/ESPARGOS/esp-sdr, GPL-3.0-or-later).

#include "sdr_rx.h"

#include <string.h>

#include <esp_event.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <heap_memory_layout.h>
#include <soc/soc.h>

#include "../../utils/log.h"
#include "../power.h"
#include "../wifi_config.h"

// Símbolos de la PHY y la ROM del S3 sin header público.
extern "C" {
void stop_tx_tone(unsigned);
void rom_pbus_workmode(void);
void rom_pbus_xpd_tx_off(void);
void rom_pbus_xpd_rx_on(unsigned);
void rom_set_rxclk_en(unsigned);
void set_chanfreq(unsigned mhz, unsigned);
void phy_force_rx_gain(unsigned manual, unsigned index);
}

SOC_RESERVE_MEMORY_REGION(cfg::sdr::WINDOW_START, cfg::sdr::WINDOW_END,
                          sdr_rx_window);

namespace sdr_rx {
namespace {

constexpr const char *TAG = "sdr";

// Bloque MAC del Wi-Fi: sin documentar por Espressif (core 3.3.12 fijado).
constexpr uint32_t SRAM_OWNER_REG = 0x600c101c; // SENSITIVE_..._SRAM_USAGE_3
constexpr uint32_t OWNER_MASK = 0xf;
constexpr uint32_t OWNER_MAC_DUMP = 4;
constexpr uint32_t DUMP_CTRL_REG = 0x60033d5c;
constexpr uint32_t DUMP_LANE_REG = 0x60033d90;
constexpr uint32_t CTRL_ARM = 1u << 31;
constexpr uint32_t CTRL_TRIGGER = 1u << 19;
constexpr uint32_t CTRL_DONE = 1u << 18;
constexpr uint32_t LANES = (1u << 6) | (2u << 12) | (3u << 18);
// Los bits 28-31 de una muestra van en cero: ninguna muestra real la iguala.
constexpr uint32_t CANARY = 0xa5a0055a;

volatile uint32_t *const window =
    reinterpret_cast<volatile uint32_t *>(cfg::sdr::WINDOW_START);
static_assert((cfg::sdr::WINDOW_END - cfg::sdr::WINDOW_START) / 4 >=
                  cfg::sdr::MAX_SAMPLES,
              "la ráfaga mayor cabe en la ventana");

bool on = false;
uint32_t mhz = cfg::sdr::FREQ_MIN_MHZ;
bool manualGain = false;
uint32_t gainIndex = 0;
Burst last = {};

bool rateBits(uint32_t rate, uint32_t &bits) {
  switch (rate) {
  case 0:
    bits = 0;
    return true; // 80 MS/s
  case 1:
    bits = 1u << 15;
    return true; // 40 MS/s
  case 6:
    bits = 1u << 16;
    return true; // 16 MS/s
  default:
    return false;
  }
}

// El driver del Wi-Fi o la AGC reactivan partes de la cadena RX: se arma
// completa antes de cada ráfaga, como en la prueba de 300/300 del DevKit.
void frontEnd() {
  esp_wifi_set_channel((mhz - 2407) / 5, WIFI_SECOND_CHAN_NONE);
  set_chanfreq(mhz, 0);
  stop_tx_tone(1);
  rom_pbus_workmode();
  rom_pbus_xpd_tx_off();
  rom_pbus_xpd_rx_on(1);
  rom_set_rxclk_en(1);
  if (manualGain) {
    phy_force_rx_gain(1, gainIndex);
  }
  esp_rom_delay_us(cfg::sdr::SETTLE_US);
}

} // namespace

bool begin() {
  if (on) {
    return true;
  }
  if (!power::usbPresent(0) || wifi_config::active()) {
    return false;
  }
  const esp_err_t loop = esp_event_loop_create_default();
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  init.static_rx_buf_num = cfg::sdr::STATIC_RX_BUFFERS;
  init.dynamic_rx_buf_num = cfg::sdr::DYNAMIC_RX_BUFFERS;
  init.static_tx_buf_num = cfg::sdr::STATIC_TX_BUFFERS;
  init.mgmt_sbuf_num = cfg::sdr::MGMT_SHORT_BUFFERS;
  init.ampdu_rx_enable = false;
  init.ampdu_tx_enable = false;
  on = (loop == ESP_OK || loop == ESP_ERR_INVALID_STATE) &&
       esp_wifi_init(&init) == ESP_OK &&
       esp_wifi_set_storage(WIFI_STORAGE_RAM) == ESP_OK &&
       esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK &&
       esp_wifi_start() == ESP_OK && esp_wifi_set_ps(WIFI_PS_NONE) == ESP_OK &&
       esp_wifi_set_promiscuous(true) == ESP_OK;
  if (!on) {
    LOG_E(TAG, "no se pudo encender el Wi-Fi");
    esp_wifi_stop();
    esp_wifi_deinit();
    return false;
  }
  power::holdAwake(power::Hold::Sdr);
  return true;
}

void update() {
  if (on && !power::usbPresent(0)) {
    LOG_I(TAG, "sin USB: receptor apagado");
    end();
  }
}

void end() {
  if (!on) {
    return;
  }
  last = {};
  phy_force_rx_gain(0, 0);
  esp_wifi_set_promiscuous(false);
  esp_wifi_stop();
  esp_wifi_deinit();
  on = false;
  power::release(power::Hold::Sdr);
}

bool active() { return on; }

bool tune(uint32_t freq) {
  // ponytail: solo centros de canal; fuera de ellos (set_rf_freq_offset de
  // esp-sdr) cuando el visor lo pida.
  if (freq < cfg::sdr::FREQ_MIN_MHZ || freq > cfg::sdr::FREQ_MAX_MHZ ||
      (freq - 2407) % 5 != 0) {
    return false;
  }
  mhz = freq;
  return true;
}

uint32_t frequency() { return mhz; }

bool setGain(bool manual, uint32_t index) {
  if (manual && index > cfg::sdr::GAIN_MAX) {
    return false;
  }
  manualGain = manual;
  gainIndex = manual ? index : 0;
  if (!manual && on) {
    phy_force_rx_gain(0, 0);
  }
  return true;
}

uint32_t transmit(uint32_t n) {
  if (!on || n == 0 || n > cfg::sdr::TX_MAX_FRAMES) {
    return 0;
  }
  esp_wifi_set_channel((mhz - 2407) / 5, WIFI_SECOND_CHAN_NONE);
  static uint32_t seq = 0;
  constexpr size_t SSID_LEN = sizeof(cfg::sdr::TX_SSID) - 1;
  uint8_t f[24 + 2 + SSID_LEN + 10 + 3] = {
      0x40, 0x00,    0x00, 0x00,             // Probe request, duración
      0xff, 0xff,    0xff, 0xff, 0xff, 0xff, // Destino: broadcast
      0x02, 0xbc,    0x26, 0,    0,    0,    // Origen: local + contador
      0xff, 0xff,    0xff, 0xff, 0xff, 0xff, // BSSID: broadcast
      0x00, 0x00,                            // Secuencia (la rellena el MAC)
      0x00, SSID_LEN};                       // Etiqueta SSID
  memcpy(&f[26], cfg::sdr::TX_SSID, SSID_LEN);
  const uint8_t tail[] = {0x01,
                          8,
                          0x82,
                          0x84,
                          0x8b,
                          0x96, // Tasas
                          0x0c,
                          0x12,
                          0x18,
                          0x24,
                          0x03,
                          1,
                          static_cast<uint8_t>((mhz - 2407) / 5)};
  memcpy(&f[26 + SSID_LEN], tail, sizeof(tail));
  uint32_t sent = 0;
  for (uint32_t i = 0; i < n; ++i, ++seq) {
    f[13] = seq >> 16;
    f[14] = seq >> 8;
    f[15] = seq;
    // Con pocos búferes TX la trama anterior sigue en el aire: esperar.
    esp_err_t e = ESP_ERR_NO_MEM;
    for (uint32_t t = 0; e == ESP_ERR_NO_MEM && t < cfg::sdr::TX_RETRIES; ++t) {
      e = esp_wifi_80211_tx(WIFI_IF_STA, f, sizeof(f), false);
      if (e == ESP_ERR_NO_MEM) {
        esp_rom_delay_us(cfg::sdr::TX_GAP_US);
      }
    }
    sent += e == ESP_OK;
    esp_rom_delay_us(cfg::sdr::TX_GAP_US);
  }
  return sent;
}

bool capture(uint32_t n, uint32_t rate, const uint32_t **words,
             uint32_t *elapsedUs) {
  uint32_t bits = 0;
  if (!on || n == 0 || n > cfg::sdr::MAX_SAMPLES || !rateBits(rate, bits)) {
    return false;
  }
  last = {};              // La ventana se sobrescribe desde aquí
  window[n - 1] = CANARY; // Si sobrevive, el motor no llenó la ráfaga
  frontEnd();

  const uint32_t owner = REG_READ(SRAM_OWNER_REG);
  const uint32_t ctrl = CTRL_ARM | bits | n;
  const int64_t t0 = esp_timer_get_time();
  REG_WRITE(DUMP_CTRL_REG, 0);
  REG_WRITE(DUMP_LANE_REG, LANES);
  REG_WRITE(SRAM_OWNER_REG, (owner & ~OWNER_MASK) | OWNER_MAC_DUMP);
  REG_WRITE(DUMP_CTRL_REG, ctrl);
  REG_WRITE(DUMP_CTRL_REG, ctrl | CTRL_TRIGGER);
  REG_WRITE(DUMP_CTRL_REG, ctrl);
  while (!(REG_READ(DUMP_CTRL_REG) & CTRL_DONE) &&
         esp_timer_get_time() - t0 < cfg::sdr::CAPTURE_TIMEOUT_US) {
  }
  const bool done = REG_READ(DUMP_CTRL_REG) & CTRL_DONE;
  const uint32_t us = static_cast<uint32_t>(esp_timer_get_time() - t0);
  REG_WRITE(DUMP_CTRL_REG, 0);
  REG_WRITE(SRAM_OWNER_REG, owner);

  if (words != nullptr) {
    *words = const_cast<const uint32_t *>(window);
  }
  if (elapsedUs != nullptr) {
    *elapsedUs = us;
  }
  const bool ok = done && window[n - 1] != CANARY;
  if (ok) {
    last = {n, mhz, rate};
  }
  return ok;
}

Burst lastBurst() { return last; }

} // namespace sdr_rx
