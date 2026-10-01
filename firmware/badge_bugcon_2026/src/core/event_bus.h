/**
 * @file event_bus.h
 * @brief Bus de eventos publicar/suscribir que desacopla los módulos.
 *
 * Modelo:
 *  - Los productores (drivers, ISRs) llaman a publish() / publishFromISR().
 *    Solo encolan; nunca ejecutan lógica de la aplicación.
 *  - dispatch() se llama desde loop() y entrega cada evento a sus
 *    suscriptores en el contexto de la tarea principal. Así los manejadores
 *    pueden usar I²C, SPI, Serial, etc. sin problemas de concurrencia.
 *
 * La cola es de FreeRTOS, por lo que publicar es seguro desde cualquier
 * tarea o interrupción. Si en el futuro se mueven módulos a tareas propias,
 * este contrato no cambia.
 */
#pragma once

#include "events.h"
#include <stddef.h>

namespace event_bus {

using Handler = void (*)(const Event &event, void *context);

/** Crea la cola. Debe llamarse antes de inicializar cualquier otro módulo. */
bool init();

/**
 * Registra un manejador para un tipo de evento.
 * @param type     Tipo a escuchar.
 * @param handler  Función a invocar en dispatch().
 * @param context  Puntero opcional que se pasa tal cual al manejador.
 */
bool subscribe(EventType type, Handler handler, void *context = nullptr);

/** Encola un evento desde código normal (no ISR). No bloquea. */
bool publish(EventType type, uint8_t source = 0, int32_t value = 0);

/** Encola un evento desde una rutina de interrupción. */
bool publishFromISR(EventType type, uint8_t source = 0, int32_t value = 0);

/**
 * Entrega hasta `maxEvents` eventos pendientes a sus suscriptores.
 * @return Número de eventos procesados.
 */
size_t dispatch(size_t maxEvents);

/** Eventos descartados por cola llena (útil para dimensionar la cola). */
uint32_t droppedCount();

} // namespace event_bus
