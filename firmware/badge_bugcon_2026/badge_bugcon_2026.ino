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
 * Los manejadores de abajo son ejemplos mínimos para comprobar el cableado;
 * la lógica real del badge se agrega como nuevos suscriptores.
 */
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
#include "src/utils/log.h"

namespace {

constexpr const char *TAG = "main";

struct Module {
  const char *name;
  bool (*init)();
};

// Orden de arranque. Agregar un módulo nuevo = agregar una línea aquí.
const Module MODULES[] = {
    {"leds", leds::init},
    {"buttons", buttons::init},
    {"accelerometer", accelerometer::init},
    {"epaper", epaper::init},
    {"ir_receiver", ir_receiver::init},
    {"ir_transmitter", ir_transmitter::init},
};

// ---------------------------------------------------------------------------
// Manejadores de ejemplo (capa de aplicación)
// ---------------------------------------------------------------------------
void onButton(const Event &event, void *) {
  const auto id = static_cast<buttons::Id>(event.source);
  const bool pressed = event.type == EventType::ButtonPressed;
  LOG_I(TAG, "botón %s %s", buttons::name(id),
        pressed ? "presionado" : "liberado");

  // Cada botón enciende "su" LED mientras está presionado.
  leds::setPixel(event.source,
                 pressed ? leds::Color{0, 0, 255} : leds::Color{0, 0, 0});
  leds::show();
}

void onLongPress(const Event &event, void *) {
  LOG_I(TAG, "pulsación larga en %s",
        buttons::name(static_cast<buttons::Id>(event.source)));
  if (static_cast<buttons::Id>(event.source) == buttons::Id::A) {
    // Ejemplo de refresco no bloqueante: el fin llega como DisplayRefreshDone.
    if (epaper::clear()) {
      epaper::startRefresh();
    }
  }
}

void onMotion(const Event &, void *) {
  accelerometer::Sample sample;
  if (accelerometer::read(sample)) {
    LOG_I(TAG, "movimiento: x=%d y=%d z=%d mg", sample.xMg, sample.yMg,
          sample.zMg);
  }
}

void onIrFrame(const Event &event, void *) {
  uint16_t durations[cfg::ir::MAX_PULSES];
  const size_t length = ir_receiver::readFrame(durations, cfg::ir::MAX_PULSES);
  LOG_I(TAG, "trama IR: %u duraciones (evento: %ld)",
        static_cast<unsigned>(length), static_cast<long>(event.value));
}

void onDisplayDone(const Event &event, void *) {
  LOG_I(TAG, "e-paper refrescada en %ld ms", static_cast<long>(event.value));
}

} // namespace

void setup() {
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
  }

  // 3. Suscripciones de la aplicación.
  event_bus::subscribe(EventType::ButtonPressed, onButton);
  event_bus::subscribe(EventType::ButtonReleased, onButton);
  event_bus::subscribe(EventType::ButtonLongPress, onLongPress);
  event_bus::subscribe(EventType::MotionDetected, onMotion);
  event_bus::subscribe(EventType::IrFrameReceived, onIrFrame);
  event_bus::subscribe(EventType::DisplayRefreshDone, onDisplayDone);

  // 4. Tareas periódicas (no bloqueantes).
  scheduler::add("buttons", buttons::update, cfg::buttons::POLL_PERIOD_MS);
  scheduler::add("ir_rx", ir_receiver::update, cfg::ir::POLL_PERIOD_MS);
  scheduler::add("epaper", epaper::update, cfg::epaper::POLL_PERIOD_MS);

  accelerometer::enableMotionInterrupt(cfg::accel::MOTION_THRESHOLD_MG);
}

void loop() {
  scheduler::run();
  event_bus::dispatch(cfg::sys::EVENTS_PER_LOOP);
  delay(1); // Cede la CPU a otras tareas de FreeRTOS
}
