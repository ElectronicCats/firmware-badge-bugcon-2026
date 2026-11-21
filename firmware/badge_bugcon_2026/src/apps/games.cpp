/**
 * @file games.cpp
 * @brief Lista de juegos (como la de Ajustes).
 */
#include "games.h"

#include "../ui/theme.h"

namespace games {
namespace {

using buttons::Id;

struct Entry {
  const char *title;
  const char *app; // Nombre en APPS[]
};

const Entry ENTRIES[] = {
    {"Penales", "penales"},
    {"Copa BugCon", "copa"},
    {"Futbolito", "futbolito"},
    {"Laberinto", "laberinto"},
};
constexpr size_t COUNT = sizeof(ENTRIES) / sizeof(ENTRIES[0]);

size_t selected = 0; // Se conserva al regresar
size_t top = 0;

const char *label(size_t i, char *) { return ENTRIES[i].title; }

void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  app_manager::Area body = theme::drawTitle(fb, area, "Juegos");
  body = theme::drawSoftkeys(fb, body, "Jugar", "Atrás");
  theme::drawList(fb, body, COUNT, selected, top, label);
}

bool onEvent(const Event &event) {
  if (theme::listEvent(event, COUNT, selected)) {
    return true;
  }
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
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
