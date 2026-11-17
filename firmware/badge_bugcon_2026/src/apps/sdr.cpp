// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file sdr.cpp
 * @brief App SDR: estado del receptor y ráfagas bajo demanda.
 */
#include "sdr.h"

#include <Arduino.h>
#include <math.h>

#include "../services/power.h"
#include "../services/sdr/sdr_host.h"
#include "../services/sdr/sdr_rx.h"
#include "../services/wifi_config.h"
#include "../ui/theme.h"
#include "../utils/log.h"

namespace sdr_app {
namespace {

constexpr const char *TAG = "sdr_app";

using app_manager::Area;
using buttons::Id;
using gfx::Color;

constexpr uint8_t CHANNELS = 13;
// Código de tasa del protocolo (sdr_rx::capture) y su valor en MS/s.
constexpr uint32_t RATES[] = {0, 1, 6};
constexpr uint8_t MSPS[] = {80, 40, 16};
constexpr uint8_t RATE_COUNT = sizeof(RATES) / sizeof(RATES[0]);
// ↑/↓ recorre las tasas y, después de la última, el modo TX.
constexpr uint8_t TX_MODE = RATE_COUNT;
constexpr uint8_t MODE_COUNT = RATE_COUNT + 1;

// Se conservan al regresar.
uint8_t channel = 6; // 2437 MHz
uint8_t rate = 0;

uint32_t bursts = 0;   // Ráfagas correctas desde que se abrió
uint32_t txFrames = 0; // Tramas que el driver aceptó desde que se abrió
bool measured = false; // Hay nivel de la última ráfaga
float dbfs = 0;
int peak = 0;
uint32_t burstUs = 0;
const char *message = nullptr; // Resultado de la última acción
bool wasOn = false;            // Para avisar si sdr_rx se apagó solo
bool hostWas = false;          // Para redibujar al abrir/cerrar el visor

uint32_t channelMhz() { return 2407 + 5 * channel; }

int signed10(uint32_t v) {
  return (v & 0x200) ? static_cast<int>(v) - 1024 : static_cast<int>(v);
}

void start() {
  if (!power::usbPresent(0)) {
    message = "Conecta el USB\nEl SDR solo va con USB";
  } else if (wifi_config::active()) {
    message = "Wi-Fi de config. encendido\nApágalo para usar el SDR";
  } else if (!sdr_rx::begin()) {
    message = "No se pudo encender\nA: reintentar";
  } else {
    sdr_rx::tune(channelMhz());
    message = "Receptor encendido";
  }
  LOG_I(TAG, "receptor %s", sdr_rx::active() ? "encendido" : "apagado");
  app_manager::invalidate();
}

// Una ráfaga: nivel RMS sin DC y pico, como `sdr cap` de la consola.
void capture() {
  const uint32_t n = cfg::sdr::MAX_SAMPLES;
  const uint32_t *iq = nullptr;
  if (!sdr_rx::capture(n, RATES[rate], &iq, &burstUs)) {
    message = "Falló la ráfaga\nA: reintentar";
    LOG_W(TAG, "ráfaga falló (%lu us)", static_cast<unsigned long>(burstUs));
    app_manager::invalidate();
    return;
  }
  double si = 0, sq = 0, p = 0;
  peak = 0;
  for (uint32_t k = 0; k < n; ++k) {
    const int i = signed10(iq[k] & 0x3ff);
    const int q = signed10((iq[k] >> 10) & 0x3ff);
    si += i;
    sq += q;
    p += i * i + q * q;
    peak = max(peak, max(abs(i), abs(q)));
  }
  const double mi = si / n, mq = sq / n;
  const double ac = p / n - mi * mi - mq * mq;
  dbfs = ac > 0 ? 20 * log10(sqrt(ac) / 512) : -99;
  measured = true;
  ++bursts;
  message = nullptr;
  LOG_I(TAG, "ráfaga %lu mhz=%lu msps=%u dbfs=%.1f peak=%d",
        static_cast<unsigned long>(bursts),
        static_cast<unsigned long>(channelMhz()), MSPS[rate], dbfs, peak);
  app_manager::invalidate();
}

// Una tanda de probe requests en el canal elegido (sdr_rx::transmit).
void transmit() {
  const uint32_t sent = sdr_rx::transmit(cfg::sdr::TX_FRAMES);
  txFrames += sent;
  message = sent == cfg::sdr::TX_FRAMES ? "Tanda emitida"
                                        : "Falló la emisión\nA: reintentar";
  LOG_I(TAG, "tx mhz=%lu enviadas=%lu/%lu total=%lu",
        static_cast<unsigned long>(channelMhz()),
        static_cast<unsigned long>(sent),
        static_cast<unsigned long>(cfg::sdr::TX_FRAMES),
        static_cast<unsigned long>(txFrames));
  app_manager::invalidate();
}

void onEnter() {
  bursts = 0;
  txFrames = 0;
  measured = false;
  start();
  wasOn = sdr_rx::active();
  hostWas = sdr_host::active();
}

void onExit() {
  sdr_rx::end();
  LOG_I(TAG, "receptor apagado");
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "SDR");
  if (sdr_host::active()) {
    body = theme::drawSoftkeys(fb, body, nullptr, "Cerrar");
    body = theme::drawFooter(fb, body, message, "B: cerrar el visor");
    const int16_t line = theme::FONT.lineHeight;
    const int16_t y = body.y + (body.h - 3 * line) / 2;
    theme::drawCentered(fb, body, y, "Visor web conectado");
    theme::drawCentered(fb, body, y + line, "El navegador controla");
    theme::drawCentered(fb, body, y + 2 * line, "canal, ganancia y tasa");
    return;
  }
  const bool tx = rate == TX_MODE;
  body = theme::drawSoftkeys(fb, body,
                             !sdr_rx::active() ? "Reintentar"
                             : tx              ? "Emitir"
                                               : "Capturar",
                             "Salir");
  body = theme::drawFooter(fb, body, message, "Izq/Der canal Arr/Ab modo");
  const int16_t line = theme::FONT.lineHeight;
  constexpr int16_t ROWS = 5;
  int16_t y = body.y + (body.h - ROWS * line) / 2;
  char text[40];
  snprintf(text, sizeof(text), "Canal %u - %lu MHz", channel,
           static_cast<unsigned long>(channelMhz()));
  theme::drawCentered(fb, body, y, text);
  y += line;
  if (tx) {
    theme::drawCentered(fb, body, y, "Modo TX - Wi-Fi 802.11");
    y += line;
    snprintf(text, sizeof(text), "Tramas: %lu",
             static_cast<unsigned long>(txFrames));
    theme::drawCentered(fb, body, y, text);
    y += line;
    theme::drawCentered(fb, body, y, "Emite en el aire.");
    theme::drawCentered(fb, body, y + line, "Usa solo en tu entorno");
    return;
  }
  snprintf(text, sizeof(text), "%u MS/s - %lu muestras", MSPS[rate],
           static_cast<unsigned long>(cfg::sdr::MAX_SAMPLES));
  theme::drawCentered(fb, body, y, text);
  y += line;
  snprintf(text, sizeof(text), "Ráfagas: %lu",
           static_cast<unsigned long>(bursts));
  theme::drawCentered(fb, body, y, text);
  y += line;
  if (measured) {
    snprintf(text, sizeof(text), "Nivel %.1f dBFS", dbfs);
    theme::drawCentered(fb, body, y, text);
    y += line;
    snprintf(text, sizeof(text), "Pico %d - %lu us", peak,
             static_cast<unsigned long>(burstUs));
    theme::drawCentered(fb, body, y, text);
  } else {
    theme::drawCentered(fb, body, y,
                        sdr_rx::active() ? "A: ráfaga - Mantén A: visor"
                                         : "Apagado");
  }
}

bool onEvent(const Event &event) {
  const Id id = static_cast<Id>(event.source);
  if (event.type == EventType::ButtonLongPress) {
    if (id == Id::A && sdr_rx::active() && !sdr_host::active()) {
      message = sdr_host::begin() ? nullptr : "No se pudo abrir el visor";
      app_manager::invalidate();
    }
    return true;
  }
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  if (sdr_host::active()) { // El puerto es del visor: solo B lo cierra
    if (id == Id::B) {
      sdr_host::end();
      message = "Visor cerrado";
    }
    return true;
  }
  switch (id) {
  case Id::Left:
  case Id::Right:
    channel = (channel - 1 +
               (static_cast<Id>(event.source) == Id::Left ? CHANNELS - 1 : 1)) %
                  CHANNELS +
              1;
    if (sdr_rx::active()) {
      sdr_rx::tune(channelMhz());
    }
    measured = false;
    app_manager::invalidate();
    return true;
  case Id::Up:
  case Id::Down:
    rate = (rate +
            (static_cast<Id>(event.source) == Id::Up ? MODE_COUNT - 1 : 1)) %
           MODE_COUNT;
    measured = false;
    message = nullptr;
    app_manager::invalidate();
    return true;
  case Id::A:
    !sdr_rx::active() ? start() : rate == TX_MODE ? transmit() : capture();
    return true;
  default:
    return false; // B: atrás
  }
}

void tick() {
  const bool isOn = sdr_rx::active();
  if (wasOn && !isOn) { // sdr_rx::update() lo apagó: se quitó el USB
    message = "Se quitó el USB\nReceptor apagado";
    app_manager::invalidate();
  }
  wasOn = isOn;
  const bool host = sdr_host::active(); // El visor abre y cierra por su cuenta
  if (host != hostWas) {
    hostWas = host;
    app_manager::invalidate();
  }
  if (isOn) {
    app_manager::holdOpen(); // Con el receptor encendido no regresa al gafete
  }
}

} // namespace

const app_manager::App APP = {"sdr",   true, onEnter, onExit,
                              onEvent, draw, tick};

} // namespace sdr_app
