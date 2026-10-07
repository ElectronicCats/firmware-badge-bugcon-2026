/**
 * @file badge_bugcon_2026.ino
 * @brief Punto de entrada del firmware del Badge BugCon 2026 (ESP32-S3).
 *
 * Patrón de integración:
 *   1. Infraestructura: bus de eventos y árbitro del bus I²C/SPI.
 *   2. Módulos de hardware: cada uno con su init(); un fallo se registra
 *      pero no detiene el arranque (el badge sigue con lo que funcione).
 *   3. Suscripciones: la aplicación decide qué hacer con cada evento.
 *      Los módulos nunca se llaman entre sí.
 *   4. Scheduler: los update() periódicos de cada módulo.
 *   5. loop(): ejecuta el scheduler y despacha eventos. Nada más.
 *
 * Por ahora la única aplicación es la consola de bring-up por bloques
 * (apps/bringup, F1.1): escribir `help` en el monitor serie. La lógica real
 * del badge se agrega como nuevas apps (§3.1 del plan).
 */
#include "src/apps/bringup.h"
#include "src/config/badge_config.h"
#include "src/core/event_bus.h"
#include "src/core/scheduler.h"
#include "src/drivers/shared_bus.h"
#include "src/peripherals/buttons.h"
#include "src/peripherals/epaper.h"
#include "src/peripherals/ir_receiver.h"
#include "src/peripherals/ir_transmitter.h"
#include "src/peripherals/leds.h"
#include "src/sensors/accelerometer.h"
#include "src/services/storage.h"
#include "src/ui/led_fx.h"
#include "src/utils/log.h"

namespace {

constexpr const char *TAG = "main";

struct Module {
  const char *name;
  bool (*init)();
};

// Orden de arranque. Agregar un módulo nuevo = agregar una línea aquí.
const Module MODULES[] = {
    {"storage", storage::init},
    {"leds", leds::init},
    {"buttons", buttons::init},
    {"accelerometer", accelerometer::init},
    {"epaper", epaper::init},
    {"ir_receiver", ir_receiver::init},
    {"ir_transmitter", ir_transmitter::init},
};

} // namespace

void setup() {
  // Guarda el log de arranque hasta que el monitor se conecte (el USB CDC
  // descarta lo que no cabe en su búfer de 256 B mientras no hay host).
  Serial.setTxBufferSize(cfg::sys::SERIAL_TX_BUFFER);
  Serial.begin(cfg::sys::SERIAL_BAUD);
  LOG_I(TAG, "%s v%s", cfg::fw::NAME, cfg::fw::VERSION);

  // 1. Infraestructura: sin esto ningún módulo puede operar.
  if (!event_bus::init() || !shared_bus::init()) {
    LOG_E(TAG, "no se pudo crear la infraestructura de FreeRTOS");
    return;
  }

  // 2. Módulos de hardware.
  for (const Module &module : MODULES) {
    const bool ok = module.init();
    LOG_I(TAG, "init %-15s %s", module.name, ok ? "OK" : "FALLÓ");
    bringup::recordModule(module.name, ok);
  }

  // 3. Suscripciones de la aplicación.
  if (!bringup::init()) {
    LOG_E(TAG, "no se pudo suscribir la consola de bring-up");
  }

  // 4. Tareas periódicas (no bloqueantes).
  scheduler::add("buttons", buttons::update, cfg::buttons::POLL_PERIOD_MS);
  scheduler::add("ir_rx", ir_receiver::update, cfg::ir::POLL_PERIOD_MS);
  scheduler::add("epaper", epaper::update, cfg::epaper::POLL_PERIOD_MS);
  scheduler::add("led_fx", led_fx::update, cfg::leds::FX_FRAME_MS);
  scheduler::add("bringup", bringup::update, cfg::bringup::POLL_PERIOD_MS);

  accelerometer::enableMotionInterrupt(cfg::accel::MOTION_THRESHOLD_MG);
  LOG_I(TAG, "consola de bring-up lista: escribe 'help'");
}

void loop() {
  scheduler::run();
  event_bus::dispatch(cfg::sys::EVENTS_PER_LOOP);
  delay(1); // Cede la CPU a otras tareas de FreeRTOS
}
