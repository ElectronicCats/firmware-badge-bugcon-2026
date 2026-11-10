// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file sdr_rx.h
 * @brief Receptor de I/Q crudo del ESP32-S3 por el MAC dump del Wi-Fi.
 *
 * Ráfagas de hasta cfg::sdr::MAX_SAMPLES muestras a 80, 40 o 16 MS/s en los
 * canales Wi-Fi de 2.4 GHz. Cada muestra es una palabra de 32 bits: I en los
 * bits 0-9, Q en 10-19 (10 bits con signo) y el índice de ganancia en 20-27.
 * Solo con USB y sin el AP de configuración: los dos usan el radio.
 */
#pragma once

#include "../../config/badge_config.h"

#include <stdint.h>

namespace sdr_rx {

/** Enciende el Wi-Fi en modo promiscuo. false sin USB o con el AP arriba. */
bool begin();
void end();
bool active();

/** Tarea periódica: apaga el receptor si se quita el USB (nunca va a pilas). */
void update();

/** Centro de un canal Wi-Fi, en MHz (cfg::sdr::FREQ_MIN/MAX_MHZ). */
bool tune(uint32_t mhz);
uint32_t frequency();

/** manual = false regresa a la AGC; index ≤ cfg::sdr::GAIN_MAX. */
bool setGain(bool manual, uint32_t index);

/**
 * Emite n probe requests crudas (broadcast, SSID cfg::sdr::TX_SSID) en el canal
 * sintonizado, a cfg::sdr::TX_GAP_US una de otra. n ≤ cfg::sdr::TX_MAX_FRAMES.
 * Devuelve cuántas aceptó el driver (0 con el receptor apagado).
 */
uint32_t transmit(uint32_t n);

/**
 * Captura una ráfaga de n muestras. rate es el código del protocolo
 * (0 = 80 MS/s, 1 = 40, 6 = 16). Firma de esdr_spectrum_acquire_fn: words
 * apunta a la ventana de captura, válida hasta la siguiente ráfaga.
 */
bool capture(uint32_t n, uint32_t rate, const uint32_t **words,
             uint32_t *elapsedUs);

/**
 * La última ráfaga que sigue íntegra en la ventana: n = 0 si no hay (receptor
 * apagado o la última captura falló). rate es el código de capture().
 */
struct Burst {
  uint32_t n, mhz, rate;
};
Burst lastBurst();

} // namespace sdr_rx

