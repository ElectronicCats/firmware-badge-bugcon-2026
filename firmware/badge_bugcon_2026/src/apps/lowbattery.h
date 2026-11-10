/**
 * @file lowbattery.h
 * @brief "Cambia las pilas": aviso tras un reinicio por brownout.
 *
 * Con las pilas casi agotadas, +3V3 baja con VBAT y el ESP32-S3 se reinicia
 * en bucle. Si el arranque es por brownout (o con `pwr low`), se dibuja el
 * gafete con el aviso encima, sin LEDs ni radio, y se entra en deep sleep:
 * cualquier botón lo despierta con un arranque normal. La e-paper conserva el
 * aviso sin energía.
 */
#pragma once

#include "../ui/app_manager.h"

namespace lowbattery {

extern const app_manager::App APP;

/** Dibuja el aviso, espera a que termine el refresco y duerme. No regresa. */
[[noreturn]] void sleepNow();

} // namespace lowbattery
