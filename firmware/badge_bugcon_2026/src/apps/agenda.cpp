/**
 * @file agenda.cpp
 * @brief Lista del programa del evento y la pantalla de cada charla.
 */
#include "agenda.h"

#include <Arduino.h>

#include "../services/agenda.h"
#include "../ui/theme.h"

namespace agenda_app {
namespace {

using app_manager::Area;
using buttons::Id;
using gfx::Color;

size_t selected = 0;
size_t first = 0; // Primer renglón visible

struct Now {
  bool clock;   // El reloj está fijado
  int index;    // Charla en curso o próxima; -1 = terminó el programa
  bool running; // index ya empezó
};

Now now() {
  tm local;
  if (!app_manager::localTime(local)) {
    return {false, -1, false};
  }
  const uint32_t date = agenda::dateOf(local);
  const uint16_t minute = local.tm_hour * 60 + local.tm_min;
  const int i = agenda::next(agenda::TALKS, agenda::COUNT, date, minute);
  return {true, i,
          i >= 0 && agenda::TALKS[i].date == date &&
              agenda::TALKS[i].start <= minute};
}

// --- Charla ------------------------------------------------------------------
void drawTalk(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Charla");
  body = theme::drawSoftkeys(fb, body, nullptr, "Atrás");
  fb.drawText(body.x + 2, body.y, agenda::TALKS[selected].detail, theme::FONT,
              Color::Black);
}

const app_manager::App TALK = {"charla", true,     nullptr, nullptr,
                               nullptr,  drawTalk, nullptr};

// --- Lista -------------------------------------------------------------------
void onEnter() {
  selected = max(now().index, 0);
  first = 0;
}

// ">" marca la charla en curso o la próxima.
int current = -1;

// El configurador fija la hora al conectar el badge (URL partida a 33 columnas).
const char *const NO_CLOCK_HINT[] = {"Conéctalo por USB en:",
                                     "electroniccats.github.io",
                                     "/badge-bugcon-2026/configurator"};
constexpr int NO_CLOCK_HINT_LINES = 3;

const char *label(size_t i, char *) {
  static char text[48];
  snprintf(text, sizeof(text), "%s%s",
           static_cast<int>(i) == current ? "> " : "  ", agenda::TALKS[i].row);
  return text;
}

// La barra de estado redibuja cada minuto: ">" avanza sola.
void draw(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Agenda");
  body = theme::drawSoftkeys(fb, body, "Ver", "Atrás");
  const gfx::Font &font = theme::FONT;
  const int16_t row = font.lineHeight;

  const Now n = now();
  // Sin hora no hay charla marcada: el pie dice qué hacer (4 renglones).
  const char *footer = !n.clock      ? "El badge no tiene la hora."
                       : n.index < 0 ? "Terminó el programa"
                       : n.running   ? "> En curso"
                                     : "> Próxima";
  const int16_t footerY =
      body.y + body.h - (n.clock ? 1 : 1 + NO_CLOCK_HINT_LINES) * row;
  fb.drawHLine(body.x, footerY - 2, body.w, Color::Black);
  theme::drawCentered(fb, body, footerY, footer);
  if (!n.clock) {
    for (int i = 0; i < NO_CLOCK_HINT_LINES; i++) {
      theme::drawCentered(fb, body, footerY + (i + 1) * row, NO_CLOCK_HINT[i]);
    }
  }

  current = n.index;
  theme::drawList(
      fb, {body.x, body.y, body.w, static_cast<int16_t>(footerY - 2 - body.y)},
      agenda::COUNT, selected, first, label);
}

bool onEvent(const Event &event) {
  if (theme::listEvent(event, agenda::COUNT, selected)) {
    return true;
  }
  if (event.type == EventType::ButtonPressed &&
      event.source == static_cast<uint8_t>(Id::A)) {
    app_manager::push(TALK);
    return true;
  }
  return false;
}

} // namespace

const app_manager::App APP = {"agenda", true, onEnter, nullptr,
                              onEvent,  draw, nullptr};

} // namespace agenda_app
