/**
 * @file power.h
 * @brief Máquina de estados de energía.
 *
 *   USB    no hay VBUS en un GPIO: host CDC con el puerto abierto
 *          (usb_protocol::hostConnected()) o el bus vivo aunque esté cerrado
 *          (SOF, Serial.isPlugged(), con cfg::power::USB_UNPLUG_MS de
 *          tolerancia). Lo alimenta el host: sin sueño y su tiempo no gasta
 *          pilas. Al desconectarse → ACTIVO. Un cargador sin datos no manda
 *          SOF: el badge se comporta como con pilas (limitación aceptada).
 *          Conectar el cable en deep sleep no lo despierta (hace falta un
 *          botón); en light sleep despierta por D+ (IO20): el host reinicia
 *          el bus y, si nadie contesta, deja de enumerarlo.
 *   ACTIVO hubo entrada en los últimos cfg::power::ACTIVE_MS, o alguien pidió
 *          holdAwake(). Entrada = botón, movimiento (INT1), golpe (Tap) o trama
 * IR. REPOSO ACTIVE_MS sin entrada. Cualquier entrada → ACTIVO. SUEÑO
 * IDLE_TO_SLEEP_MS en REPOSO. Cualquier entrada → ACTIVO.
 *
 * Lo que hace el badge en cada estado: en REPOSO, light sleep
 * (lightSleep()); en SUEÑO, deep sleep (deepSleep()).
 *
 * Periféricos: CPU a cfg::power::CPU_MHZ desde init(); radio apagado
 * salvo con el AP de wifi_config, que lo apaga y libera al terminar; el
 * acelerómetro siempre en low-power con INT1 de movimiento; la e-paper en
 * deep sleep tras cada refresco; LEDs con el brillo y la corriente limitados
 * por led_fx y en (0,0,0) al terminar cada efecto y antes del deep sleep.
 *
 * Deep sleep: con el gafete en la e-paper, LEDs en (0,0,0) y el panel
 * en su sueño profundo. Despierta por ext1 (cualquier botón en bajo, con los
 * pull-ups del dominio RTC: los botones no tienen externos) o ext0 (INT1 en
 * alto, solo si hay acelerómetro); el TSOP no despierta. Al despertar el
 * badge se reinicia (reset = DEEPSLEEP): init() da un destello en los LEDs,
 * el .ino no pone la pantalla de bienvenida y la e-paper reconoce el gafete
 * que ya muestra y no refresca (epaper::show()). Si deepSleep() no puede
 * (botón presionado, INT1 activo, gafete no dibujado), SUEÑO hace light sleep.
 *
 * Light sleep: el core Arduino viene sin CONFIG_PM_ENABLE (ni tickless
 * idle), así que esp_pm_configure() no sirve y loop() llama a lightSleep()
 * cuando no hay nada en curso. Despierta cuando cambia el nivel de un botón,
 * de la salida del TSOP o de INT1 (si hay acelerómetro), o tras
 * cfg::power::LIGHT_SLEEP_MAX_MS. Millis() sigue contando dormido. No duerme
 * en USB: el S3 no despierta por USB y el primer comando del
 * host esperaría al timer.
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
  Wifi, // SoftAP de configuración encendido
  Ir,   // Búsqueda o intercambio IR en curso
  Qa,   // App qa o badge dorado
  Game, // Partido de futbolito sin pausa: inclinar no genera eventos
#if BADGE_SDR
  Sdr, // Receptor SDR con el Wi-Fi encendido
#endif
  Count
};

/**
 * Se suscribe a la entrada (botones, movimiento, IR). Tras un deep sleep,
 * anota la causa, regresa los botones al GPIO digital y enciende un LED
 * (llamar después de leds::init()).
 */
bool init();

State state();
const char *stateName(State state);
const char *holdName(Hold hold);

void holdAwake(Hold who);
void release(Hold who);
/** Bits por Hold de quienes mantienen ACTIVO (0 = nadie). */
uint8_t holds();

/**
 * true si hay USB (como State::Usb: puerto abierto o bus vivo, salvo
 * `pwr usb 1`). Espera hasta waitMs al primer SOF: recién encendido o tras un
 * deep sleep el host tarda en enumerar. Para decidir en setup(), antes de que
 * corra update().
 */
bool usbPresent(uint32_t waitMs);

/** ms desde la última entrada; no corre con un hold ni con USB. */
uint32_t idleMs();

/**
 * ms acumulados en cada estado desde el encendido o un reset:
 * sobreviven al deep sleep, que cuenta como SUEÑO.
 */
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

/**
 * Deep sleep si toca: SUEÑO sin hold y sin USB (como lightSleep()), ningún
 * botón presionado ni INT1 activo (despertaría de inmediato). Llamar desde
 * loop() en las mismas condiciones que lightSleep() y con el gafete ya
 * dibujado (la raíz de la UI). Si duerme, no regresa.
 * @return false si no tocaba.
 */
bool deepSleep();

/**
 * Deep sleep ya, sin revisar el estado (consola `pwr deep`). timerMs > 0 =
 * despierta también por timer. Con `pwr wake <botón>` armado, el ULP baja
 * ese botón cfg::power::TEST_WAKE_DELAY_MS después (prueba de ext1 sin
 * nadie). No regresa.
 */
[[noreturn]] void deepSleepNow(uint32_t timerMs);

/** Contadores desde el encendido o un reset (sobreviven al deep sleep). */
struct SleepStats {
  uint32_t sleeps;     // Light sleeps
  uint32_t pinWakes;   // De ellos, terminados por un pin (no por el timer)
  uint32_t sleptMs;    // Tiempo dormido
  int32_t responseMs;  // Último despertar por pin → primera entrada; -1 = nunca
  uint32_t deepSleeps; // Deep sleeps desde que se encendió
  // Causa del último arranque: "-" (no fue deep sleep), "timer",
  // "boton:<gpio>", "int1" u "otra".
  const char *wakeCause;
  // Fin del deep sleep → LED encendido, con el despertar programado (timer
  // o el ULP de `pwr wake`); -1 = no se sabe.
  int32_t wakeMs;
};
SleepStats sleepStats();

/**
 * Solo pruebas (`pwr usb 1`): el bus USB vivo con el puerto cerrado no cuenta
 * como USB (REPOSO, SUEÑO y sus sueños, como con pilas), para probar en el
 * DevKit, que siempre está conectado. Al abrir el puerto, los
 * comandos del primer segundo pueden perderse. Se olvida al reiniciar.
 */
void allowSleepOnUsb(bool allow);

/**
 * Prueba del light sleep sin nadie que presione (consola `pwr wake`): en el
 * próximo light sleep, ya armado el despertar, lleva `pin` a su nivel de
 * despertar y lo suelta cfg::power::TEST_WAKE_HOLD_MS después. Un botón: salida
 * en bajo (como presionarlo). IR_RX: IO18 deja de ser salida y el pull-up de
 * IO17 sube la línea (solo con el puente IO18 → IO17 del DevKit). En deep sleep
 * (deepSleepNow()), un botón lo baja el ULP; IR_RX e INT1 no aplican.
 * @return false si `pin` no despierta al badge.
 */
bool testWake(int8_t pin);

} // namespace power
