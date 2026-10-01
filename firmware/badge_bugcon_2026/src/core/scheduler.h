/**
 * @file scheduler.h
 * @brief Planificador cooperativo de tareas periódicas.
 *
 * Cada módulo que necesita trabajo periódico (sondeo de botones, fin de
 * trama IR, estado de la e-paper...) expone una función update() y se
 * registra aquí con su periodo. loop() llama a scheduler::run().
 *
 * Por qué cooperativo y no una tarea FreeRTOS por módulo: el bus I²C/SPI es
 * compartido y los updates son cortos; un único hilo evita condiciones de
 * carrera y simplifica la depuración. Si un módulo llega a necesitar tiempo
 * real estricto, se le crea su propia tarea y sigue comunicándose por el
 * bus de eventos sin cambiar a los demás.
 *
 * Regla: una tarea registrada NO debe bloquear (nada de delay() largos).
 */
#pragma once

#include <stdint.h>

namespace scheduler {

using TaskFunction = void (*)();

/**
 * Registra una tarea periódica.
 * @param name      Nombre para depuración.
 * @param function  Función a ejecutar.
 * @param periodMs  Periodo en milisegundos (0 = en cada vuelta de loop()).
 */
bool add(const char *name, TaskFunction function, uint32_t periodMs);

/** Ejecuta las tareas cuyo periodo ya venció. Llamar desde loop(). */
void run();

} // namespace scheduler
