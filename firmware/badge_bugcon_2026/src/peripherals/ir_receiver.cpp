/**
 * @file ir_receiver.cpp
 * @brief Captura de tiempos IR por interrupción de GPIO.
 *
 * Estado compartido entre la ISR y la tarea principal, protegido con un
 * spinlock. Una trama solo empieza a guardarse en un flanco que llega tras un
 * silencio (o justo después de habilitar), así nunca se entregan tramas
 * cortadas por la mitad.
 */
#include "ir_receiver.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"

namespace ir_receiver {
namespace {

// Cada duración guardada es < FRAME_GAP_US salvo las fundidas por el filtro,
// que se saturan a 16 bits.
static_assert(cfg::ir::FRAME_GAP_US <= UINT16_MAX,
              "FRAME_GAP_US no cabe en uint16_t");

enum Phase : uint8_t {
  WAIT_SILENCE, // El siguiente flanco abre trama solo si llega tras silencio
  WAIT_START,   // El siguiente flanco abre trama
  CAPTURE,      // Guardando duraciones
};

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
uint16_t pulses[cfg::ir::MAX_PULSES];
volatile size_t count = 0;
volatile uint32_t lastEdgeUs = 0;
volatile uint32_t endUs = 0;   // Último flanco de la trama lista
uint32_t readEndUs = 0;        // El de la última que entregó readFrame()
volatile uint32_t carryUs = 0; // Lo que el filtro sumará a la siguiente
volatile uint8_t phase = WAIT_SILENCE;
volatile bool frameReady = false; // Trama completa, pendiente de leer
volatile bool overflowed = false; // La trama actual ya no cupo
bool notified = false;            // Ya se publicó el evento de esta trama
bool enabled_ = false;
Stats counters = {};

void ARDUINO_ISR_ATTR onEdge() {
  const uint32_t now = micros();
  portENTER_CRITICAL_ISR(&lock);
  const uint32_t previous = lastEdgeUs;
  const uint32_t gap = now - previous;
  lastEdgeUs = now;
  if (frameReady) {
    // Búfer ocupado hasta readFrame(): se descarta.
  } else if (phase == CAPTURE && gap >= cfg::ir::FRAME_GAP_US && count > 0) {
    frameReady = true; // update() no alcanzó a cerrarla
    endUs = previous;
  } else if (phase != CAPTURE || gap >= cfg::ir::FRAME_GAP_US) {
    if (phase != WAIT_SILENCE || gap >= cfg::ir::FRAME_GAP_US) {
      phase = CAPTURE; // Este flanco abre la trama
      count = 0;
      carryUs = 0;
      overflowed = false;
    }
  } else if (gap < cfg::ir::GLITCH_MAX_US) {
    ++counters.glitches;
    if (count == 0) {
      phase = WAIT_START; // El flanco que abrió la trama era ruido
    } else {
      count = count - 1; // Se funde: anterior + glitch + siguiente
      carryUs = pulses[count] + gap;
    }
  } else if (count < cfg::ir::MAX_PULSES) {
    pulses[count] = static_cast<uint16_t>(min<uint32_t>(gap + carryUs, 0xFFFF));
    count = count + 1;
    carryUs = 0;
  } else if (!overflowed) {
    overflowed = true;
    ++counters.overflows;
  }
  portEXIT_CRITICAL_ISR(&lock);
}

} // namespace

bool init() {
  pinMode(cfg::pins::IR_RX, INPUT_PULLUP);
  setEnabled(true);
  return true;
}

void setEnabled(bool enabled) {
  if (enabled == enabled_) {
    return;
  }
  enabled_ = enabled;
  if (enabled) {
    portENTER_CRITICAL(&lock);
    if (!frameReady) {
      count = 0;
      phase = WAIT_START;
    }
    portEXIT_CRITICAL(&lock);
    attachInterrupt(digitalPinToInterrupt(cfg::pins::IR_RX), onEdge, CHANGE);
  } else {
    detachInterrupt(digitalPinToInterrupt(cfg::pins::IR_RX));
  }
}

bool enabled() { return enabled_; }

bool busy() {
  portENTER_CRITICAL(&lock);
  // Una trama capturada que aún no se lee también cuenta: el light sleep
  // (F4.2) no debe dejarla sin evento y, hasta readFrame(), el búfer descarta
  // los flancos de otra (F7.5: el par que transmitía justo entonces la perdía).
  const bool open = phase == CAPTURE && count > 0;
  const bool recent = micros() - lastEdgeUs < cfg::ir::FRAME_GAP_US;
  portEXIT_CRITICAL(&lock);
  return enabled_ && (recent || open);
}

void update() {
  bool publishNow = false;
  size_t length = 0;

  portENTER_CRITICAL(&lock);
  if (!frameReady && phase == CAPTURE && count > 0 &&
      micros() - lastEdgeUs >= cfg::ir::FRAME_GAP_US) {
    frameReady = true;
    endUs = lastEdgeUs;
  }
  if (frameReady && !notified) {
    notified = true;
    publishNow = true;
    length = count;
    ++counters.frames;
  }
  portEXIT_CRITICAL(&lock);

  if (publishNow) {
    event_bus::publish(EventType::IrFrameReceived, 0, length);
  }
}

size_t readFrame(uint16_t *durationsUs, size_t maxLength) {
  size_t copied = 0;
  portENTER_CRITICAL(&lock);
  if (frameReady) {
    copied = min(static_cast<size_t>(count), maxLength);
    memcpy(durationsUs, pulses, copied * sizeof(pulses[0]));
    readEndUs = endUs;
    count = 0;
    frameReady = false;
    phase = WAIT_SILENCE;
    notified = false;
  }
  portEXIT_CRITICAL(&lock);
  return copied;
}

uint32_t lastFrameEndUs() { return readEndUs; }

Stats stats() {
  portENTER_CRITICAL(&lock);
  const Stats s = counters;
  portEXIT_CRITICAL(&lock);
  return s;
}

} // namespace ir_receiver
