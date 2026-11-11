/**
 * @file challenges.cpp
 * @brief Pantalla de los retos: los de N3 y el reto de villas.
 */
#include "challenges.h"

#include <Arduino.h>

#include "../services/challenge_engine.h"
#include "../services/villa_tour.h"
#include "../ui/theme.h"

namespace challenges {
namespace {

using app_manager::Area;
using gfx::Color;
namespace ce = challenge_engine;

size_t selected = 0;
size_t top = 0; // Caben todos: no se mueve

const char *label(size_t i, char *right) {
  const ce::State state = ce::state(i);
  // Sin sus datos en el vestidor el reto no se puede jugar: ni "abierta".
  strlcpy(right,
          ce::available(i) || state == ce::State::Solved ? ce::stateName(state)
                                                          : "-",
          theme::LIST_RIGHT);
  static char name[24];
  snprintf(name, sizeof(name), "%u %s", static_cast<unsigned>(i + 1),
           specials::def(ce::award(i)).name);
  return name;
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  size_t solved = 0;
  for (size_t i = 0; i < ce::count(); ++i) {
    solved += ce::state(i) == ce::State::Solved;
  }
  char title[24];
  snprintf(title, sizeof(title), "Retos %u/%u", static_cast<unsigned>(solved),
           static_cast<unsigned>(ce::count()));
  Area body = theme::drawTitle(fb, area, title);
  body = theme::drawSoftkeys(fb, body, nullptr, "Atrás");

  const gfx::Font &font = theme::FONT;
  const int16_t row = font.lineHeight;
  // Para quien entra sin buscar los retos: que sepa que no son para todos.
  fb.drawText(body.x + 2, body.y, "Retos para hackers:\nempieza en Acerca de.",
              font, Color::Black);
  body.y += 2 * row + row / 2;
  body.h -= 2 * row + row / 2;
  const Area list = {body.x, body.y, body.w,
                     static_cast<int16_t>(ce::count() * cfg::ui::LIST_ROW_H)};
  int16_t y =
      theme::drawList(fb, list, ce::count(), selected, top, label).y + row / 2;
  fb.drawHLine(body.x, y - row / 4, body.w, Color::Black);
  const char *hint = ce::hint(selected);
  char tour[48];
  if (!ce::available(selected)) {
    hint = "Este badge no trae\neste reto.";
  } else if (hint == nullptr && selected == ce::VILLA_STAGE) {
    snprintf(tour, sizeof(tour), "Visita las %u villas\npara abrirlo: %u/%u.",
             static_cast<unsigned>(card::TEAM_COUNT),
             static_cast<unsigned>(villa_tour::visitedCount()),
             static_cast<unsigned>(card::TEAM_COUNT));
    hint = tour;
  } else if (hint == nullptr) {
    hint = "Supera la etapa anterior\npara ver la pista.";
  }
  fb.drawText(body.x + 2, y, hint, font, Color::Black);
  if (selected == ce::FINAL_STAGE &&
      ce::state(selected) != ce::State::Locked) {
    char shares[24];
    snprintf(shares, sizeof(shares), "Tiros reunidos: %u",
             static_cast<unsigned>(ce::shareCount()));
    fb.drawText(body.x + 2, y + 3 * row, shares, font, Color::Black);
  }
  theme::drawFooter(fb, body, "Entrega la flag por USB:", "FLAG <texto>");
}

bool onEvent(const Event &event) {
  return theme::listEvent(event, ce::count(), selected);
}

} // namespace

const app_manager::App APP = {"challenges", true, nullptr, nullptr,
                              onEvent,      draw, nullptr};

} // namespace challenges
