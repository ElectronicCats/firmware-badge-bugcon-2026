/**
 * @file settings.cpp
 * @brief Pantallas de Ajustes y la confirmación de los borrados.
 */
#include "settings.h"

#include <Arduino.h>

#include "../services/album.h"
#include "../services/card.h"
#include "../services/challenge_engine.h"
#include "../services/champion.h"
#include "../services/ir_remote.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"
#include "cup.h"
#include "futbolito.h"
#include "penalty.h"
#include "tvgone.h"

namespace settings {
namespace {

constexpr const char *TAG = "ajustes";

using app_manager::Area;
using buttons::Id;
using gfx::Color;

enum Option : uint8_t { PROGRESS, DATA, OPTION_COUNT };

struct Choice {
  const char *label;
  const char *question;
  const char *lines; // Lo que se borra, un renglón por '\n'
  const char *done;
};

const Choice CHOICES[OPTION_COUNT] = {
    {"Borrar progreso", "¿Borrar progreso?",
     "Se borran:\n- Récords de los juegos\n- Estampas del álbum\n- Tiros "
     "de los retos",
     "Progreso borrado"},
    {"Borrar datos", "¿Borrar datos?",
     "Se borran:\n- Récords de los juegos\n- Estampas del álbum\n- Tiros "
     "de los retos\n- Tu estampa y nickname\nEl badge queda de fábrica.",
     "Datos borrados"},
};

size_t selected = 0;
const char *notice = nullptr; // Resultado del último borrado
bool armed = false;           // A se presionó ya en la confirmación

bool isPress(const Event &event, Id id) {
  return event.type == EventType::ButtonPressed &&
         event.source == static_cast<uint8_t>(id);
}

bool isLongPress(const Event &event, Id id) {
  return event.type == EventType::ButtonLongPress &&
         event.source == static_cast<uint8_t>(id);
}

// Progreso primero: card::reset() re-firma las especiales que queden.
bool erase(size_t option) {
  bool ok = penalty_app::clearRecords();
  ok = album::clear() && ok;
  ok = challenge_engine::clearShares() && ok;
  ok = champion::clear() && ok;
  if (option == DATA) {
    ok = cup_app::resetTutorial() && ok;
    ok = futbolito_app::resetTutorial() && ok;
    ok = tvgone::reset() && ok;
    ok = ir_remote::reset() && ok;
    ok = card::reset() && ok;
  }
  LOG_I(TAG, "%s: %s", CHOICES[option].label, ok ? "ok" : "falló");
  return ok;
}

// --- Confirmación ------------------------------------------------------------
void onConfirmEnter() {
  armed = false;
  led_fx::play(led_fx::Effect::Error);
}

void onConfirmExit() { led_fx::stop(); }

// Los parpadeos rojos se repiten mientras la pregunta está en pantalla.
void confirmTick() {
  if (led_fx::current() == led_fx::Effect::None) {
    led_fx::play(led_fx::Effect::Error);
  }
}

void drawConfirm(gfx::Framebuffer &fb, const Area &area) {
  const Choice &c = CHOICES[selected];
  Area body = theme::drawTitle(fb, area, c.question);
  // Un toque no borra: la tecla dice que hay que sostenerla.
  body = theme::drawSoftkeys(fb, body, "Mantén: borrar", "Cancelar");
  const int16_t row = theme::FONT.lineHeight;
  fb.drawText(body.x + 2, body.y + row / 2, c.lines, theme::FONT, Color::Black);
  theme::drawCentered(fb, body, body.y + body.h - 2 * row,
                      "No se puede deshacer.");
  theme::drawCentered(fb, body, body.y + body.h - row, "Mantén A para borrar");
}

// A sostenida desde la lista no cuenta: hay que soltarla y volver a
// presionarla aquí. B (sin atender) cancela.
bool onConfirmEvent(const Event &event) {
  if (isPress(event, Id::A)) {
    armed = true;
    return true;
  }
  if (!isLongPress(event, Id::A)) {
    return false;
  }
  if (armed) {
    const bool ok = erase(selected);
    app_manager::pop();
    notice = ok ? CHOICES[selected].done : "No se pudo borrar";
    if (!ok) {
      led_fx::play(led_fx::Effect::Error);
    }
    app_manager::invalidate();
  }
  return true;
}

const app_manager::App CONFIRM = {"confirmar",   true,           onConfirmEnter,
                                  onConfirmExit, onConfirmEvent, drawConfirm,
                                  confirmTick};

// --- Lista -------------------------------------------------------------------
void onEnter() { notice = nullptr; }

void draw(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Ajustes");
  body = theme::drawSoftkeys(fb, body, "Elegir", "Atrás");
  const gfx::Font &font = theme::FONT;
  const int16_t row = font.lineHeight;
  for (size_t i = 0; i < OPTION_COUNT; ++i) {
    const int16_t y = body.y + i * row;
    Color ink = Color::Black;
    if (i == selected) {
      fb.fillRect(body.x, y, body.w, row, Color::Black);
      ink = Color::White;
    }
    fb.drawText(body.x + 2, y, CHOICES[i].label, font, ink);
  }
  if (notice != nullptr) {
    theme::drawCentered(fb, body, body.y + body.h - row, notice);
  }
}

bool onEvent(const Event &event) {
  if (isPress(event, Id::Up) || isPress(event, Id::Down)) {
    selected = (selected + 1) % OPTION_COUNT; // Dos opciones
    notice = nullptr;
    app_manager::invalidate();
  } else if (isPress(event, Id::A)) {
    app_manager::push(CONFIRM);
  } else {
    return false;
  }
  return true;
}

} // namespace

const app_manager::App APP = {"settings", true, onEnter, nullptr,
                              onEvent,    draw, nullptr};

} // namespace settings
