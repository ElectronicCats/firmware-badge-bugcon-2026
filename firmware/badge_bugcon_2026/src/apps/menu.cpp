/**
 * @file menu.cpp
 * @brief Menú principal en lista y la pantalla "Próximamente".
 */
#include "menu.h"

#include <Arduino.h>

#include "../peripherals/buttons.h"
#include "../ui/led_fx.h"

namespace menu {
namespace {

using buttons::Id;
using gfx::Color;

struct Entry {
  const char *title;
  const char *app; // Nombre en APPS[]
};

// Secciones del menú de F2.6, en su orden.
constexpr Entry ENTRIES[] = {
    {"Mi Estampa", "card"},  {"Álbum", "album"},        {"Infrarrojo", "ir"},
    {"Juegos", "games"},     {"Herramientas", "tools"}, {"Retos", "challenges"},
    {"Ajustes", "settings"}, {"Agenda", "agenda"},      {"Acerca de", "about"},
};
constexpr size_t COUNT = sizeof(ENTRIES) / sizeof(ENTRIES[0]);

const gfx::Font &FONT = gfx::FONT_6X10;

// Se conservan al regresar al menú, como en los teléfonos SE.
size_t selected = 0;
size_t firstVisible = 0;
size_t visibleRows = 1; // Las fija draw() según el área de la pantalla

bool isPress(const Event &event, Id id) {
  return event.type == EventType::ButtonPressed &&
         event.source == static_cast<uint8_t>(id);
}

void centered(gfx::Framebuffer &fb, const app_manager::Area &area, int16_t y,
              const char *text) {
  const int16_t width = gfx::Framebuffer::textWidth(text, FONT);
  fb.drawText(area.x + (area.w - width) / 2, y, text, FONT, Color::Black);
}

// --- Próximamente ------------------------------------------------------------
// Sección cuya app todavía no existe. A lanza un gol en los LEDs: sirve para
// ver que el efecto de una app reemplaza al destello del botón.
const char *pendingTitle = "";

void drawPending(gfx::Framebuffer &fb, const app_manager::Area &area) {
  centered(fb, area, area.y + 4, pendingTitle);
  centered(fb, area, area.y + 18, "Próximamente");
  centered(fb, area, area.y + area.h - 10, "A: ¡gol!  B: atrás");
}

bool onPendingEvent(const Event &event) {
  if (isPress(event, Id::A)) {
    led_fx::play(led_fx::Effect::Goal);
    return true;
  }
  return false;
}

const app_manager::App PENDING = {"pendiente",    true,        nullptr, nullptr,
                                  onPendingEvent, drawPending, nullptr};

// --- Menú --------------------------------------------------------------------
void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  visibleRows = max<size_t>(area.h / FONT.lineHeight, 1);
  for (size_t row = 0; row < visibleRows && firstVisible + row < COUNT; ++row) {
    const size_t index = firstVisible + row;
    const int16_t y = area.y + row * FONT.lineHeight;
    Color ink = Color::Black;
    if (index == selected) {
      fb.fillRect(area.x, y, area.w, FONT.lineHeight, Color::Black);
      ink = Color::White;
    }
    fb.drawText(area.x + 3, y, ENTRIES[index].title, FONT, ink);
  }
}

void moveTo(size_t index) {
  selected = index;
  if (selected < firstVisible) {
    firstVisible = selected;
  } else if (selected >= firstVisible + visibleRows) {
    firstVisible = selected - visibleRows + 1;
  }
  app_manager::invalidate();
}

bool onEvent(const Event &event) {
  if (isPress(event, Id::Up)) {
    moveTo((selected + COUNT - 1) % COUNT);
  } else if (isPress(event, Id::Down)) {
    moveTo((selected + 1) % COUNT);
  } else if (isPress(event, Id::A)) {
    const Entry &entry = ENTRIES[selected];
    if (!app_manager::open(entry.app)) {
      pendingTitle = entry.title;
      app_manager::push(PENDING);
    }
  } else {
    return false;
  }
  return true;
}

} // namespace

const app_manager::App APP = {"menu",  true, nullptr, nullptr,
                              onEvent, draw, nullptr};

} // namespace menu
