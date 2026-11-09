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

// La barra de estado redibuja cada minuto: ">" avanza sola.
void draw(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Agenda");
  body = theme::drawSoftkeys(fb, body, "Ver", "Atrás");
  const gfx::Font &font = theme::FONT;
  const int16_t row = font.lineHeight;

  const Now n = now();
  // Sin hora no hay charla marcada: el pie dice qué hacer (2 renglones).
  const char *footer = !n.clock      ? "El badge no tiene la hora."
                       : n.index < 0 ? "Terminó el programa"
                       : n.running   ? "> En curso"
                                     : "> Próxima";
  const int16_t footerY = body.y + body.h - (n.clock ? 1 : 2) * row;
  fb.drawHLine(body.x, footerY - 2, body.w, Color::Black);
  theme::drawCentered(fb, body, footerY, footer);
  if (!n.clock) {
    theme::drawCentered(fb, body, footerY + row,
                        "Pídela en la mesa de soporte.");
  }

  const int16_t textX = body.x + 2 + gfx::Framebuffer::textWidth("> ", font);
  const size_t visible = (footerY - 2 - body.y) / row;
  if (selected < first) {
    first = selected;
  } else if (selected >= first + visible) {
    first = selected - visible + 1;
  }
  for (size_t i = first; i < agenda::COUNT && i < first + visible; ++i) {
    const int16_t y = body.y + (i - first) * row;
    Color ink = Color::Black;
    if (i == selected) {
      fb.fillRect(body.x, y, body.w, row, Color::Black);
      ink = Color::White;
    }
    if (static_cast<int>(i) == n.index) {
      fb.drawText(body.x + 2, y, ">", font, ink);
    }
    fb.drawText(textX, y, agenda::TALKS[i].row, font, ink);
  }
}

bool onEvent(const Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
  if (id == Id::Up || id == Id::Down) {
    selected =
        (selected + (id == Id::Up ? agenda::COUNT - 1 : 1)) % agenda::COUNT;
    app_manager::invalidate();
    return true;
  }
  if (id == Id::A) {
    app_manager::push(TALK);
    return true;
  }
  return false;
}

} // namespace

const app_manager::App APP = {"agenda", true, onEnter, nullptr,
                              onEvent,  draw, nullptr};

} // namespace agenda_app
