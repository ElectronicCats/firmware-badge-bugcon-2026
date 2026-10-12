/**
 * @file power.h
 * @brief Máquina de estados de energía (F4.1, §F4 del plan).
 *
 *   USB    host CDC con el puerto abierto (usb_protocol::hostConnected(); no
 *          hay VBUS en un GPIO, H-3). Sin sueño. Al desconectarse → ACTIVO.
 *   ACTIVO hubo entrada en los últimos cfg::power::ACTIVE_MS, o alguien pidió
 *          holdAwake(). Entrada = botón, movimiento (INT1) o trama IR.
 *   REPOSO ACTIVE_MS sin entrada. Cualquier entrada → ACTIVO.
 *   SUEÑO  IDLE_TO_SLEEP_MS en REPOSO. Cualquier entrada → ACTIVO.
 *
 * Aquí solo se decide el estado; lo que hace el badge en cada uno (light
 * sleep, F4.2; deep sleep con ext1, F4.3; periféricos, F4.4) lo leen esas
 * tareas con state(). Por eso SUEÑO todavía no duerme: es el estado lógico
 * que F4.3 convertirá en deep sleep (del que se sale con un reinicio).
 *
 * holdAwake(): un servicio ocupado (AP de Wi-Fi, intercambio IR) mantiene
 * ACTIVO; con release() empieza a contar ACTIVE_MS. Cada dueño tiene su bit,
 * así que pedirlo dos veces o soltar sin haber pedido no descuadra nada.
 */
#pragma once

#include <stdint.h>

namespace power {

enum class State : uint8_t { Active, Idle, Sleep, Usb, Count };

enum class Hold : uint8_t {
  Wifi, // SoftAP de configuración encendido (F6.11)
  Ir,   // Búsqueda o intercambio IR en curso (F3)
  Count
};

/** Se suscribe a la entrada (botones, movimiento, IR). */
bool init();

State state();
const char *stateName(State state);
const char *holdName(Hold hold);

void holdAwake(Hold who);
void release(Hold who);
/** Bits por Hold de quienes mantienen ACTIVO (0 = nadie). */
uint8_t holds();

/** ms desde la última entrada; no corre con un hold ni con USB. */
uint32_t idleMs();

/** ms acumulados en cada estado desde el arranque (F4.5/F4.7). */
uint32_t timeInMs(State state);

/** Recalcula el estado. Registrar en el scheduler. */
void update();

} // namespace power
