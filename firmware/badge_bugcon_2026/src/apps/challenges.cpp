/**
 * @file challenges.cpp
 * @brief Pantalla de los retos de N3.
 */
#include "challenges.h"

#include <Arduino.h>

#include "../services/challenge_engine.h"
#include "../ui/theme.h"

namespace challenges {
namespace {

using app_manager::Area;
using buttons::Id;
using gfx::Color;
namespace ce = challenge_engine;

size_t selected = 0;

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
  for (size_t i = 0; i < ce::count(); ++i) {
    const int16_t y = body.y + i * row;
    Color ink = Color::Black;
    if (i == selected) {
      fb.fillRect(body.x, y, body.w, row, Color::Black);
      ink = Color::White;
    }
    char name[24];
    snprintf(name, sizeof(name), "%u %s", static_cast<unsigned>(i + 1),
             specials::def(ce::award(i)).name);
    fb.drawText(body.x + 2, y, name, font, ink);
    const char *state = ce::stateName(ce::state(i));
    fb.drawText(body.x + body.w - gfx::Framebuffer::textWidth(state, font) - 2,
                y, state, font, ink);
  }
  int16_t y = body.y + ce::count() * row + row / 2;
  fb.drawHLine(body.x, y - row / 4, body.w, Color::Black);
  const char *hint = ce::hint(selected);
  if (!ce::available()) {
    hint = "Este badge no trae los\nretos.";
  } else if (hint == nullptr) {
    hint = "Supera la etapa anterior\npara ver la pista.";
  }
  fb.drawText(body.x + 2, y, hint, font, Color::Black);
  if (selected == ce::count() - 1 && ce::state(selected) != ce::State::Locked) {
    char shares[24];
    snprintf(shares, sizeof(shares), "Tiros reunidos: %u",
             static_cast<unsigned>(ce::shareCount()));
    fb.drawText(body.x + 2, y + 3 * row, shares, font, Color::Black);
  }
  theme::drawCentered(fb, body, body.y + body.h - 2 * row,
                      "Entrega la flag por USB:");
  theme::drawCentered(fb, body, body.y + body.h - row, "FLAG <texto>");
}

bool onEvent(const Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
  if (id != Id::Up && id != Id::Down) {
    return false;
  }
  selected = (selected + (id == Id::Up ? ce::count() - 1 : 1)) % ce::count();
  app_manager::invalidate();
  return true;
}

} // namespace

const app_manager::App APP = {"challenges", true, nullptr, nullptr,
                              onEvent,      draw, nullptr};

} // namespace challenges
