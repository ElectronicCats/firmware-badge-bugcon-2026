/**
 * @file games.cpp
 * @brief Lista de juegos (como la de Ajustes).
 */
#include "games.h"

#include "../ui/theme.h"

namespace games {
namespace {

using buttons::Id;
using gfx::Color;

struct Entry {
  const char *title;
  const char *app; // Nombre en APPS[]
};

const Entry ENTRIES[] = {
    {"Penales", "penales"},
    {"Copa BugCon", "copa"},
    {"Futbolito", "futbolito"},
};
constexpr size_t COUNT = sizeof(ENTRIES) / sizeof(ENTRIES[0]);

size_t selected = 0; // Se conserva al regresar

void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  app_manager::Area body = theme::drawTitle(fb, area, "Juegos");
  body = theme::drawSoftkeys(fb, body, "Jugar", "Atrás");
  const int16_t row = theme::FONT.lineHeight;
  for (size_t i = 0; i < COUNT; ++i) {
    const int16_t y = body.y + i * row;
    Color ink = Color::Black;
    if (i == selected) {
      fb.fillRect(body.x, y, body.w, row, Color::Black);
      ink = Color::White;
    }
    fb.drawText(body.x + 2, y, ENTRIES[i].title, theme::FONT, ink);
  }
}

bool onEvent(const Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
  if (id == Id::Up || id == Id::Down) {
    selected = (selected + (id == Id::Up ? COUNT - 1 : 1)) % COUNT;
    app_manager::invalidate();
    return true;
  }
  if (id == Id::A) {
    app_manager::open(ENTRIES[selected].app);
    return true;
  }
  return false;
}

} // namespace

const app_manager::App APP = {"games", true, nullptr, nullptr,
                              onEvent, draw, nullptr};

} // namespace games
