/**
 * @file ir_share.cpp
 * @brief Menú Infrarrojo, búsqueda, recepción y resultado del intercambio.
 *
 * Como en el resto del tema, la pantalla no se anima (en la e-paper cada
 * cambio es un refresco): solo cambia al cambiar de estado. El movimiento lo
 * ponen los LEDs: radar mientras se busca o intercambia, gol al recibir y
 * error si falla lo que el usuario pidió.
 */
#include "ir_share.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/buttons.h"
#include "../services/album.h"
#include "../services/album_avatars.h"
#include "../services/card.h"
#include "../services/ir_link.h"
#include "../services/villa_tour.h"
#include "../ui/card_face.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "card.h"

namespace ir_share {
namespace {

using app_manager::Area;
using buttons::Id;
using gfx::Color;
using ir_session::Result;
using ir_session::State;

bool isPress(const Event &event, Id id) {
  return event.type == EventType::ButtonPressed &&
         event.source == static_cast<uint8_t>(id);
}

bool running() {
  const State state = ir_link::state();
  return state == State::Searching || state == State::Exchanging;
}

const app_manager::App *top() {
  return app_manager::at(app_manager::depth() - 1);
}

// Dos (o tres) renglones centrados en el área.
void drawLines(gfx::Framebuffer &fb, const Area &area, const char *first,
               const char *second, const char *third = nullptr) {
  const int16_t line = theme::FONT.lineHeight;
  const int16_t y = area.y + (area.h - (third != nullptr ? 3 : 2) * line) / 2;
  theme::drawCentered(fb, area, y, first);
  theme::drawCentered(fb, area, y + line, second);
  if (third != nullptr) {
    theme::drawCentered(fb, area, y + 2 * line, third);
  }
}

// --- Menú Infrarrojo ---------------------------------------------------------
enum Item : uint8_t {
  ITEM_SEND,
  ITEM_RECEIVE,
  ITEM_PORT,
  ITEM_TVGONE,
  ITEM_REMOTE,
  ITEM_COUNT
};
size_t selected = 0;
size_t first = 0; // Primer renglón visible

const char *itemText(size_t item, char *) {
  switch (item) {
  case ITEM_SEND:
    return "Enviar mi estampa";
  case ITEM_RECEIVE:
    return "Recibir";
  case ITEM_TVGONE:
    return "TV-Gone";
  case ITEM_REMOTE:
    return "Control remoto";
  default:
    return ir_link::portActive() ? "Apagar recepción" : "Activar recepción";
  }
}

// Lista a pantalla completa: el título ocupa el lugar de la barra de estado.
void drawMenu(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Infrarrojo");
  body = theme::drawSoftkeys(fb, body, "Elegir", "Atrás");
  theme::drawList(fb, body, ITEM_COUNT, selected, first, itemText);
}

bool onMenuEvent(const Event &event) {
  if (theme::listEvent(event, ITEM_COUNT, selected)) {
    return true;
  }
  if (isPress(event, Id::A)) {
    if (selected == ITEM_SEND) {
      card_app::exchange(SEND);
    } else if (selected == ITEM_RECEIVE) {
      card_app::exchange(RECEIVE);
    } else if (selected == ITEM_TVGONE) {
      app_manager::open("tvgone"); // apps/tvgone
    } else if (selected == ITEM_REMOTE) {
      app_manager::open("remote"); // apps/remote
    } else if (!ir_link::portActive() && card::defaultNickname()) {
      card_app::exchange(RECEIVE); // Bloqueo: pide el nombre
    } else {
      ir_link::setPort(!ir_link::portActive());
    }
  } else {
    return false;
  }
  return true;
}

// --- Enviar ------------------------------------------------------------------
void onSendEnter() { ir_link::startExchange(); }

void onSendExit() {
  if (running()) {
    ir_link::cancel();
  }
}

void drawSend(gfx::Framebuffer &fb, const Area &area) {
  const State state = ir_link::state();
  const bool busy = running();
  const Area body = theme::drawSoftkeys(fb, area, busy ? nullptr : "Reintentar",
                                        busy ? "Cancelar" : "Atrás");
  if (state == State::Searching) {
    drawLines(fb, body, "Buscando...", "Junta las puntas de arriba");
  } else if (state == State::Exchanging) {
    drawLines(fb, body, "Intercambiando...", "No muevas el badge");
  } else {
    switch (ir_link::result()) {
    case Result::NotFound:
      drawLines(fb, body, "No se encontró otro badge",
                "Pídele que presione A+B");
      break;
    case Result::Timeout:
      drawLines(fb, body, "Se perdió la conexión", "Junta más las puntas");
      break;
    case Result::Rejected:
      drawLines(fb, body, "Estampa", "rechazada");
      break;
    case Result::Cancelled:
      drawLines(fb, body, "Cancelado", "");
      break;
    default:
      drawLines(fb, body, "Listo", "");
      break;
    }
  }
}

bool onSendEvent(const Event &event) {
  // A y B siguen presionados tras el A+B del gafete: sus pulsaciones largas
  // no deben regresar a la raíz.
  if (event.type == EventType::ButtonLongPress) {
    return true;
  }
  if (isPress(event, Id::A) && !running()) {
    ir_link::startExchange();
    app_manager::invalidate();
    return true;
  }
  return false; // B: atrás (onSendExit cancela)
}

// --- Recibir -----------------------------------------------------------------
void onReceiveEnter() {
  if (!ir_link::portActive()) {
    ir_link::setPort(true);
  }
}

void drawReceive(gfx::Framebuffer &fb, const Area &area) {
  const bool active = ir_link::portActive();
  const Area body =
      theme::drawSoftkeys(fb, area, active ? "Desactivar" : "Activar", "Atrás");
  if (ir_link::state() == State::Exchanging) {
    drawLines(fb, body, "Intercambiando...", "No muevas el badge");
  } else if (active) {
    drawLines(fb, body, "Recepción activa", "Esperando estampa");
  } else {
    drawLines(fb, body, "Recepción", "apagada");
  }
}

// A apaga o enciende el puerto y se queda aquí; B regresa.
bool onReceiveEvent(const Event &event) {
  if (!isPress(event, Id::A)) {
    return false;
  }
  ir_link::setPort(!ir_link::portActive());
  app_manager::invalidate();
  return true;
}

// --- Resultado ---------------------------------------------------------------
void drawResult(gfx::Framebuffer &fb, const Area &area) {
  const card::Card &theirs = ir_link::peer().card;
  // El maestro de una villa se anuncia por la villa, no por su nickname.
  const bool master = villa_tour::isMaster(theirs.badgeNo);
  char nick[32]; // Cabe cualquier nombre de villa
  memcpy(nick, theirs.nickname, card::NICK_BYTES);
  nick[card::NICK_BYTES] = '\0';
  if (master) {
    strlcpy(nick, card::teamName(villa_tour::villaOf(theirs.badgeNo)),
            sizeof(nick));
  }

  const Area body = theme::drawSoftkeys(fb, area, "OK", "Atrás");
  const gfx::Font &font = theme::FONT;
  // services/album la guardó antes (se suscribe primero a IrLinkChanged).
  char title[24] = "Estampa recibida";
  const album::Result added = album::lastResult();
  if (added == album::Result::Added) {
    snprintf(title, sizeof(title), "¡Nueva! %u/%u",
             master ? villa_tour::visitedCount() : album::collected(),
             master ? card::TEAM_COUNT : cfg::album::ATTENDEES);
  } else if (added == album::Result::Updated ||
             added == album::Result::Duplicate) {
    // Con datos nuevos o no
    strlcpy(title, master ? "Ya tenías esta villa" : "Ya la tenías",
            sizeof(title));
  } else if (added == album::Result::Full) {
    strlcpy(title, "Álbum lleno", sizeof(title));
  } else if (added != album::Result::None) {
    strlcpy(title, "No se guardó", sizeof(title)); // Inválida o sin flash
  }
  const int16_t titleW =
      theme::ICON_SIZE + 4 + gfx::Framebuffer::textWidth(title, font);
  const int16_t x = body.x + (body.w - titleW) / 2;
  theme::drawIcon(fb, x, body.y, theme::ICON_ENVELOPE, 1, Color::Black);
  fb.drawText(x + theme::ICON_SIZE + 4,
              body.y + (theme::ICON_SIZE - font.lineHeight) / 2, title, font,
              Color::Black);

  // Su avatar (de este intercambio o de uno anterior) bajo el título.
  uint8_t avatar[album_avatars::BYTES];
  const bool hasAvatar = album_avatars::get(theirs.badgeNo, avatar);
  int16_t top = body.y + theme::ICON_SIZE + 1;
  if (hasAvatar) {
    constexpr int16_t SIDE = cfg::ir::AVATAR_SIDE;
    card_face::drawAvatar(fb, body.x + (body.w - SIDE) / 2, top, SIDE, avatar,
                          SIDE);
    top += SIDE + 2;
  }
  // La fase corrió y su avatar no llegó: que se vuelvan a juntar.
  const ir_link::AvatarStatus phase = ir_link::avatarStatus();
  const bool incomplete = !hasAvatar && theirs.badgeNo != 0 &&
                          ir_link::peer().avatarCrc != 0 &&
                          phase.result != ir_avatar::Result::None;

  // Nickname grande en lo que queda; la villa abajo si cabe.
  const char *team = master ? nullptr : card::teamName(theirs.team);
  if (incomplete) {
    team = "Avatar incompleto";
  }
  int16_t height = body.y + body.h - top;
  if (team != nullptr && height >= 16 + font.lineHeight) {
    height -= font.lineHeight;
    theme::drawCentered(fb, body, top + height, team);
  }
  const gfx::Font &big = theme::fitFont(nick, body.w - 4, height);
  theme::drawCentered(fb, body, top + (height - big.lineHeight) / 2, nick,
                      Color::Black, big);
}

// A se presionó con el resultado arriba (no venía sostenida de abajo).
bool resultA = false;

// A (al soltarla) o B cierran. A sostenida no llega a la pantalla de abajo
// (en el Control remoto, aprender o borrar).
bool onResultEvent(const Event &event) {
  const bool isA = event.source == static_cast<uint8_t>(Id::A);
  if (isPress(event, Id::A)) {
    resultA = true;
  } else if (event.type == EventType::ButtonReleased && isA) {
    if (resultA) {
      resultA = false;
      app_manager::pop();
    }
  } else if (!(event.type == EventType::ButtonLongPress && isA)) {
    return false; // B: atrás
  }
  return true;
}

const app_manager::App RESULT = {"irresult",    true,       nullptr, nullptr,
                                 onResultEvent, drawResult, nullptr};

// --- Pasando avatares --------------------------------------------------------
// Una sola pantalla para toda la fase (un refresco de la e-paper frena el
// enlace): el tiempo que sale es el que queda al dibujarla; el avance va en
// los LEDs.
uint32_t phaseAt = 0; // millis() cuando terminó la estampa y empezó la fase
bool passing = false; // PASSING ya se pidió en esta fase

void drawPassing(gfx::Framebuffer &fb, const Area &area) {
  const Area body = theme::drawSoftkeys(fb, area, nullptr, "Cancelar");
  const uint32_t used = ir_link::lastExchangeMs() + (millis() - phaseAt);
  const uint32_t left = used < cfg::ir::POSTURE_MS
                            ? (cfg::ir::POSTURE_MS - used + 999) / 1000
                            : 0;
  char limit[24];
  snprintf(limit, sizeof(limit), "Hasta %lu s",
           static_cast<unsigned long>(left));
  drawLines(fb, body, "Pasando avatares...", "No separes los badges", limit);
}

// Un aviso en la cola que ya no tiene fase se cierra solo; con la fase en
// curso, el regreso a la raíz por falta de botones no la corta.
void onPassingTick() {
  if (ir_link::avatarActive()) {
    app_manager::holdOpen();
  } else {
    app_manager::pop();
  }
}

// B (o cerrarlo de cualquier forma con la fase en curso) la cancela. A y B
// siguen presionados tras el A+B del gafete: sus pulsaciones largas no cuentan.
void onPassingExit() {
  if (ir_link::avatarActive()) {
    ir_link::cancel();
  }
}

bool onPassingEvent(const Event &event) {
  return event.type == EventType::ButtonLongPress;
}

const app_manager::App PASSING = {"irpass",      true,           nullptr,
                                  onPassingExit, onPassingEvent, drawPassing,
                                  onPassingTick};

// --- Eventos del enlace ------------------------------------------------------
// Con el resultado de la estampa (Ok) ya recibido pero el avatar en camino:
// la pantalla espera a que termine (un refresco de la e-paper frena el IR).
bool resultDeferred = false;

void showResult(Result result) {
  const app_manager::App *shown = top();
  if (result == Result::Ok) {
    led_fx::play(led_fx::Effect::Goal);
    if (shown == &SEND || shown == &RECEIVE) {
      app_manager::pop();
    }
    if (shown != &RESULT) {
      resultA = false;
      app_manager::notify(RESULT); // Tras un aviso que ya esté arriba
    }
  } else if (result != Result::None && result != Result::Cancelled &&
             shown == &SEND) {
    led_fx::play(led_fx::Effect::Error); // Falló lo que el usuario pidió
  } else if (led_fx::current() == led_fx::Effect::Radar) {
    led_fx::stop(); // Cancelado, o falló en segundo plano: en silencio
  }
}

void onLinkChanged(const Event &event, void *) {
  app_manager::setIrActive(ir_link::portActive());
  const auto result = static_cast<Result>(event.value);
  if (ir_link::avatarActive()) {
    // La estampa ya llegó: hasta que termine la fase, ni un refresco más que
    // el de PASSING (que sale con el primer trozo; ver onAvatarChanged).
    if (result == Result::Ok && !resultDeferred && !app_manager::paused()) {
      led_fx::meter(0);
      phaseAt = millis();
      passing = false;
    }
    resultDeferred = resultDeferred || result == Result::Ok;
    return;
  }
  app_manager::invalidate();
  if (app_manager::paused()) {
    return; // La consola está probando; sin LEDs ni pantallas
  }
  if (running()) {
    if (led_fx::current() != led_fx::Effect::Radar) {
      led_fx::play(led_fx::Effect::Radar);
    }
    return;
  }
  showResult(result);
}

// source 0 = la fase terminó; 1 = avanzó (solo los LEDs: lo más lento de los
// dos sentidos, que corren a la par).
void onAvatarChanged(const Event &event, void *) {
  if (event.source != 0) {
    if (resultDeferred && !app_manager::paused()) {
      const uint8_t sent = event.value & 0xFF;
      const uint8_t received = (event.value >> 8) & 0xFF;
      const uint8_t done = max(sent, received);
      led_fx::meter(done * 255 / ir_avatar::CHUNKS);
      // "Ya tengo el tuyo" confirma los seis trozos de golpe y dura menos de
      // medio segundo: no merece una pantalla. Una transferencia de verdad
      // avanza de a un trozo.
      if (!passing && done < ir_avatar::CHUNKS) {
        passing = true;
        app_manager::notify(PASSING);
      }
    }
    return;
  }
  if (top() == &PASSING) {
    app_manager::pop(); // onPassingExit no cancela: la fase ya terminó
  }
  app_manager::invalidate();
  if (resultDeferred) {
    resultDeferred = false;
    if (!app_manager::paused()) {
      showResult(Result::Ok);
    }
  }
}

} // namespace

bool init() {
  return event_bus::subscribe(EventType::IrLinkChanged, onLinkChanged) &&
         event_bus::subscribe(EventType::IrAvatarChanged, onAvatarChanged);
}

const app_manager::App MENU = {"ir",        true,     nullptr, nullptr,
                               onMenuEvent, drawMenu, nullptr};
const app_manager::App SEND = {"irxchg",    true,     onSendEnter, onSendExit,
                               onSendEvent, drawSend, nullptr};
const app_manager::App RECEIVE = {"irrecv", true,           onReceiveEnter,
                                  nullptr,  onReceiveEvent, drawReceive,
                                  nullptr};

} // namespace ir_share
