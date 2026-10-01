/**
 * @file event_bus.cpp
 * @brief Implementación del bus de eventos sobre una cola de FreeRTOS.
 */
#include "event_bus.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "../config/badge_config.h"

namespace event_bus {
namespace {

struct Subscriber {
  EventType type;
  Handler handler;
  void *context;
};

QueueHandle_t queue = nullptr;
Subscriber subscribers[cfg::sys::MAX_SUBSCRIBERS];
size_t subscriberCount = 0;
volatile uint32_t dropped = 0;

} // namespace

bool init() {
  if (queue == nullptr) {
    queue = xQueueCreate(cfg::sys::EVENT_QUEUE_LENGTH, sizeof(Event));
  }
  return queue != nullptr;
}

bool subscribe(EventType type, Handler handler, void *context) {
  if (handler == nullptr || subscriberCount >= cfg::sys::MAX_SUBSCRIBERS) {
    return false;
  }
  subscribers[subscriberCount++] = {type, handler, context};
  return true;
}

bool publish(EventType type, uint8_t source, int32_t value) {
  const Event event{type, source, value, millis()};
  if (queue == nullptr || xQueueSend(queue, &event, 0) != pdTRUE) {
    dropped = dropped + 1;
    return false;
  }
  return true;
}

bool ARDUINO_ISR_ATTR publishFromISR(EventType type, uint8_t source,
                                     int32_t value) {
  const Event event{type, source, value, millis()};
  BaseType_t higherPriorityWoken = pdFALSE;
  if (queue == nullptr ||
      xQueueSendFromISR(queue, &event, &higherPriorityWoken) != pdTRUE) {
    dropped = dropped + 1;
    return false;
  }
  if (higherPriorityWoken) {
    portYIELD_FROM_ISR();
  }
  return true;
}

size_t dispatch(size_t maxEvents) {
  if (queue == nullptr) {
    return 0;
  }
  size_t processed = 0;
  Event event;
  while (processed < maxEvents && xQueueReceive(queue, &event, 0) == pdTRUE) {
    for (size_t i = 0; i < subscriberCount; ++i) {
      if (subscribers[i].type == event.type) {
        subscribers[i].handler(event, subscribers[i].context);
      }
    }
    ++processed;
  }
  return processed;
}

uint32_t droppedCount() { return dropped; }

} // namespace event_bus
