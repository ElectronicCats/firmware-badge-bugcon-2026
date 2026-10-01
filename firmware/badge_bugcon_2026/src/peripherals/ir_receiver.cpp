/**
 * @file ir_receiver.cpp
 * @brief Captura de tiempos IR por interrupción de GPIO.
 *
 * Estado compartido entre la ISR y la tarea principal, protegido con un
 * spinlock. Una trama solo empieza a guardarse después de un silencio
 * (synced), así nunca se entregan tramas cortadas por la mitad.
 */
#include "ir_receiver.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"

namespace ir_receiver {
namespace {

// Las duraciones guardadas son siempre < FRAME_GAP_US; deben caber en 16 bits.
static_assert(cfg::ir::FRAME_GAP_US <= UINT16_MAX,
              "FRAME_GAP_US no cabe en uint16_t");

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
volatile uint16_t pulses[cfg::ir::MAX_PULSES];
volatile size_t count = 0;
volatile uint32_t lastEdgeUs = 0;
volatile bool synced = false;     // Se vio el silencio previo a la trama
volatile bool frameReady = false; // Trama completa, pendiente de leer
bool notified = false;            // Ya se publicó el evento de esta trama

void ARDUINO_ISR_ATTR onEdge() {
  const uint32_t now = micros();
  portENTER_CRITICAL_ISR(&lock);
  const uint32_t gap = now - lastEdgeUs;
  lastEdgeUs = now;
  if (!frameReady) {
    if (gap >= cfg::ir::FRAME_GAP_US) {
      // Flanco tras un silencio: cierra la trama previa o arranca una nueva.
      if (count > 0) {
        frameReady = true;
      } else {
        synced = true;
      }
    } else if (synced && count < cfg::ir::MAX_PULSES) {
      pulses[count] = static_cast<uint16_t>(gap);
      count = count + 1;
    }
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
  if (enabled) {
    attachInterrupt(digitalPinToInterrupt(cfg::pins::IR_RX), onEdge, CHANGE);
  } else {
    detachInterrupt(digitalPinToInterrupt(cfg::pins::IR_RX));
  }
}

void update() {
  bool publishNow = false;
  size_t length = 0;

  portENTER_CRITICAL(&lock);
  if (!frameReady && count > 0 &&
      micros() - lastEdgeUs >= cfg::ir::FRAME_GAP_US) {
    frameReady = true;
  }
  if (frameReady && !notified) {
    notified = true;
    publishNow = true;
    length = count;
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
    for (size_t i = 0; i < copied; ++i) {
      durationsUs[i] = pulses[i];
    }
    count = 0;
    frameReady = false;
    synced = false;
    notified = false;
  }
  portEXIT_CRITICAL(&lock);
  return copied;
}

} // namespace ir_receiver
