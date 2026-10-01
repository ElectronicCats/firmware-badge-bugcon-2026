/**
 * @file buttons.h
 * @brief Lectura de los 6 botones de usuario con antirrebote y pulsación larga.
 *
 * Los botones van a GND con un capacitor de 0.1 µF y SIN pull-up externo,
 * así que init() habilita el pull-up interno de cada GPIO.
 *
 * Se leen por sondeo (update() cada cfg::buttons::POLL_PERIOD_MS) en lugar
 * de por interrupción: con el filtro RC de hardware y 6 entradas, el sondeo
 * es más simple y no pierde eventos. Para despertar de sueño profundo se
 * puede usar ext1 (todos los pines son RTC GPIO) sin tocar esta interfaz.
 *
 * Eventos publicados: ButtonPressed, ButtonReleased, ButtonLongPress
 * (source = Id, value = ms que lleva presionado).
 */
#pragma once

#include <stdint.h>

namespace buttons {

enum class Id : uint8_t { Up, Down, Left, Right, A, B, Count };

/** Configura los GPIO con pull-up interno. */
bool init();

/** Sondeo + antirrebote. Registrar en el scheduler. */
void update();

/** Estado estable (ya filtrado) del botón. */
bool isPressed(Id id);

/** Nombre legible para logs. */
const char *name(Id id);

} // namespace buttons
