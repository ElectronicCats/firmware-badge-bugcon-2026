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
  // Golpe en la mesa o en el badge (click del acelerómetro en modo juego).
  // Lo publica accelerometer::readClick() fuera de la ISR; source =
  // 0, value = CLICK_SRC. Cuenta como entrada (power, app_manager).
  Tap,

  // Infrarrojo. value = número de duraciones capturadas en la trama.
  IrFrameReceived,
  // El transmisor IR terminó de enviar. value = tiempo en el aire en ms.
  IrTxDone,
  // services/ir_link cambió de estado (puerto, búsqueda, intercambio).
  // source = ir_session::State nuevo; value = ir_session::Result si con este
  // cambio terminó un intercambio, 0 (Result::None) si no.
  IrLinkChanged,
  // La fase del avatar de services/ir_link (después de la estampa) avanzó o
  // terminó. source = 1 mientras dura, 0 al terminar; value = trozos que ya
  // mandé | trozos que ya tengo << 8, o ir_avatar::Result al terminar.
  IrAvatarChanged,
  // services/cup_link cambió de estado o resolvió una jugada. source
  // = cup_link::State nuevo; value = cup_link::Result si con este cambio
  // terminó el intercambio, 0 (Result::None) si no. apps/cup pide la
  // táctica resuelta con cup_link::Session::takePlay().
  CupLinkChanged,

  // E-paper. value = duración del refresco en ms.
  DisplayRefreshDone,

  // El host pidió mostrar una imagen por USB (services/usb_protocol: UPLD,
  // SHOW, CLR). source = slot, o slots::NONE para la pantalla en blanco;
  // value = 0. apps/frame la muestra.
  ImageShowRequested,

  // services/card guardó un cambio de mi estampa (consola, USB NICK/CARD/
  // AVTR). source = 0, value = 0. La UI la redibuja (gafete).
  CardChanged,

  // services/album guardó album.bin (alta, actualización o carga en lote).
  // source = 0, value = estampas en el álbum. services/specials revisa los
  // hitos de colección.
  AlbumChanged,

  // services/specials pegó una estampa especial nueva. source = tipo
  // (card::SPECIAL o card::CHALLENGE), value = número. La UI la anuncia.
  SpecialAwarded,

  Count // Debe quedar al final
};

struct Event {
  EventType type;
  uint8_t source;     // Instancia que lo generó (p. ej. el id del botón)
  int32_t value;      // Dato asociado; su significado depende de `type`
  uint32_t timestamp; // millis() al momento de publicarse
};
