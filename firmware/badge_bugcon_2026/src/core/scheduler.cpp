/**
 * @file scheduler.cpp
 * @brief Implementación del planificador cooperativo basado en millis().
 */
#include "scheduler.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../utils/log.h"

namespace scheduler {
namespace {

struct Task {
  const char *name;
  TaskFunction function;
  uint32_t periodMs;
  uint32_t lastRunMs;
};

Task tasks[cfg::sys::MAX_SCHEDULED_TASKS];
size_t taskCount = 0;

} // namespace

bool add(const char *name, TaskFunction function, uint32_t periodMs) {
  if (function == nullptr || taskCount >= cfg::sys::MAX_SCHEDULED_TASKS) {
    LOG_E("sched", "no se pudo registrar '%s'", name);
    return false;
  }
  tasks[taskCount++] = {name, function, periodMs, millis()};
  return true;
}

void run() {
  const uint32_t now = millis();
  for (size_t i = 0; i < taskCount; ++i) {
    Task &task = tasks[i];
    // La resta sin signo maneja correctamente el desbordamiento de millis().
    if (now - task.lastRunMs >= task.periodMs) {
      task.lastRunMs = now;
      task.function();
    }
  }
}

} // namespace scheduler
