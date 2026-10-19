/**
 * @file menu.cpp
 * @brief Menú principal en cuadrícula 3×3 y la pantalla "Próximamente".
 */
#include "menu.h"

#include <Arduino.h>

#include "../peripherals/buttons.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"

namespace menu {
namespace {

using buttons::Id;
using gfx::Color;

struct Entry {
  const char *title;
  const char *app; // Nombre en APPS[]
  const theme::Icon &icon;
};

// Secciones del menú de F2.6, en su orden (por filas).
const Entry ENTRIES[] = {
    {"Mi Estampa", "card", theme::ICON_CARD},
    {"Álbum", "album", theme::ICON_ALBUM},
    {"Infrarrojo", "ir", theme::ICON_IR},
    {"Juegos", "games", theme::ICON_GAMES},
    {"Herramientas", "escritorio", theme::ICON_TOOLS}, // F11.1
    {"Retos", "challenges", theme::ICON_CHALLENGES},
    {"Ajustes", "settings", theme::ICON_SETTINGS},
    {"Agenda", "agenda", theme::ICON_AGENDA},
    {"Acerca de", "about", theme::ICON_ABOUT},
};
constexpr size_t COUNT = sizeof(ENTRIES) / sizeof(ENTRIES[0]);
constexpr size_t COLUMNS = 3;
constexpr size_t ROWS = (COUNT + COLUMNS - 1) / COLUMNS;

// Se conserva al regresar al menú, como en los teléfonos SE.
size_t selected = 0;

bool isPress(const Event &event, Id id) {
  return event.type == EventType::ButtonPressed &&
         event.source == static_cast<uint8_t>(id);
}

// --- Próximamente ------------------------------------------------------------
// Sección cuya app todavía no existe. A lanza un gol en los LEDs: sirve para
// ver que el efecto de una app reemplaza al destello del botón.
const char *pendingTitle = "";

void drawPending(gfx::Framebuffer &fb, const app_manager::Area &area) {
  app_manager::Area body = theme::drawTitle(fb, area, pendingTitle);
  body = theme::drawSoftkeys(fb, body, "¡Gol!", "Atrás");
  theme::drawCentered(fb, body, body.y + (body.h - theme::FONT.lineHeight) / 2,
                      "Próximamente");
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
// Pantalla completa: el título de la sección elegida ocupa el lugar de la
// barra de estado (en la OLED no caben las dos con iconos de 16 px). Las
// celdas son a lo más cuadradas y los iconos crecen ×2, ×3... si caben, así
// que en un panel más grande la cuadrícula se ve igual, solo más grande.
void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  const app_manager::Area grid =
      theme::drawTitle(fb, area, ENTRIES[selected].title);
  const int16_t cellW = grid.w / COLUMNS;
  const int16_t cellH = min<int16_t>(grid.h / ROWS, cellW);
  const int16_t scale =
      max<int16_t>((min(cellW, cellH) - 2) / theme::ICON_SIZE, 1);
  const int16_t iconSize = theme::ICON_SIZE * scale;
  // La selección abarca el icono y un margen, no toda la celda: menos tinta
  // que cambia en cada movimiento (fantasma en la e-paper).
  const int16_t markW = min<int16_t>(cellW, iconSize + 8);
  const int16_t left = grid.x + (grid.w - cellW * COLUMNS) / 2;
  const int16_t top = grid.y + (grid.h - cellH * ROWS) / 2;

  for (size_t i = 0; i < COUNT; ++i) {
    const int16_t x = left + (i % COLUMNS) * cellW;
    const int16_t y = top + (i / COLUMNS) * cellH;
    Color ink = Color::Black;
    if (i == selected) {
      fb.fillRect(x + (cellW - markW) / 2, y, markW, cellH, Color::Black);
      ink = Color::White;
    }
    theme::drawIcon(fb, x + (cellW - iconSize) / 2, y + (cellH - iconSize) / 2,
                    ENTRIES[i].icon, scale, ink);
  }
}

void moveBy(int step) {
  selected = (selected + COUNT + step) % COUNT;
  app_manager::invalidate();
}

// Izquierda/derecha avanzan en orden (de una fila a la siguiente) y
// arriba/abajo cambian de fila en la misma columna; todo da la vuelta.
bool onEvent(const Event &event) {
  if (isPress(event, Id::Left)) {
    moveBy(-1);
  } else if (isPress(event, Id::Right)) {
    moveBy(1);
  } else if (isPress(event, Id::Up)) {
    moveBy(-static_cast<int>(COLUMNS));
  } else if (isPress(event, Id::Down)) {
    moveBy(static_cast<int>(COLUMNS));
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

const app_manager::App APP = {"menu",  false, nullptr, nullptr,
                              onEvent, draw,  nullptr};

} // namespace menu
