// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file sdr.h
 * @brief App SDR: el receptor de I/Q crudo (services/sdr/sdr_rx) en la
 * e-paper. Menú > Herramientas > SDR.
 *
 * Al abrirla enciende el receptor (solo con USB y sin el AP de
 * configuración; si no, dice por qué) y al salir lo apaga.
 *  - ←/→: canal Wi-Fi 1-13 (centro del canal).
 *  - ↑/↓: tasa de muestreo (80, 40, 16 MS/s).
 *  - A: captura una ráfaga de cfg::sdr::MAX_SAMPLES muestras y muestra el
 *    nivel (RMS sin DC, en dBFS), el pico y cuántas ráfagas van. Sin
 *    receptor, A lo vuelve a intentar.
 *  - B: regresa a Herramientas.
 *
 * La e-paper se redibuja solo por un botón o un cambio de estado (sin
 * medidor continuo); el detalle vivo es del visor web por USB. Si se quita
 * el USB con el receptor encendido, lo apaga.
 *
 * Solo existe con BADGE_SDR (badge_config.h).
 */
#pragma once

#include "../config/badge_config.h"

#if BADGE_SDR

#include "../ui/app_manager.h"

namespace sdr_app {

extern const app_manager::App APP;

} // namespace sdr_app

#endif
