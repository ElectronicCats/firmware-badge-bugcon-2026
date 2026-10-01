/**
 * @file events.h
 * @brief Catálogo de eventos del sistema.
 *
 * Los módulos de hardware NO se llaman entre sí: publican eventos en el bus
 * (core/event_bus.h) y la aplicación se suscribe a los que le interesan.
 * Para agregar un evento nuevo basta con añadirlo a EventType y documentar
 * el significado de `source` y `value`.
 */
#pragma once

#include <stdint.h>

enum class EventType : uint8_t {
  None = 0,

  // Botones. source = buttons::Id, value = duración de la pulsación en ms
  // (0 en ButtonPressed).
  ButtonPressed,
  ButtonReleased,
  ButtonLongPress,

  // Acelerómetro. Publicado desde la ISR de INT1; value = 0.
  // La lectura I²C se hace fuera de la ISR, en quien atienda el evento.
  MotionDetected,

  // Infrarrojo. value = número de duraciones capturadas en la trama.
  IrFrameReceived,

  // E-paper. value = duración del refresco en ms.
  DisplayRefreshDone,

  Count // Debe quedar al final
};

struct Event {
  EventType type;
  uint8_t source;     // Instancia que lo generó (p. ej. el id del botón)
  int32_t value;      // Dato asociado; su significado depende de `type`
  uint32_t timestamp; // millis() al momento de publicarse
};
