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
 * Lo que hace el badge en cada estado: en REPOSO, light sleep (F4.2,
 * lightSleep()); deep sleep con ext1, F4.3; periféricos, F4.4. SUEÑO todavía
 * no duerme profundo: es el estado lógico que F4.3 convertirá en deep sleep
 * (del que se sale con un reinicio); hasta entonces también hace light sleep.
 *
 * Light sleep (F4.2): el core Arduino viene sin CONFIG_PM_ENABLE (ni tickless
 * idle), así que esp_pm_configure() no sirve y loop() llama a lightSleep()
 * cuando no hay nada en curso. Despierta cuando cambia el nivel de un botón,
 * de la salida del TSOP o de INT1 (si hay acelerómetro), o tras
 * cfg::power::LIGHT_SLEEP_MAX_MS. Millis() sigue contando dormido. No duerme
 * con el bus USB vivo aunque el puerto esté cerrado (R-13, F4.6): el S3 no
 * despierta por USB y el primer comando del host esperaría al timer. Con un
 * cargador sin datos (sin SOF) sí duerme, como con pilas.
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

/**
 * Light sleep si toca: REPOSO o SUEÑO sin hold y sin USB, y no se acaba de
 * despertar por un pin (cfg::power::WAKE_GRACE_MS). Llamar desde loop() solo
 * cuando nada esté en curso (refresco, animación, trama IR, eventos).
 * @return true si durmió.
 */
bool lightSleep();

struct SleepStats {
  uint32_t sleeps;    // Light sleeps
  uint32_t pinWakes;  // De ellos, terminados por un pin (no por el timer)
  uint32_t sleptMs;   // Tiempo dormido
  int32_t responseMs; // Último despertar por pin → primera entrada; -1 = nunca
};
SleepStats sleepStats();

} // namespace power
