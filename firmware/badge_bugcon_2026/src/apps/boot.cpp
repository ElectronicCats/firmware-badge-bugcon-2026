/**
 * @file boot.cpp
 * @brief Pantalla de arranque con la ola de LEDs.
 */
#include "boot.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"

namespace boot {
namespace {

constexpr int16_t MAX_SCALE = 4;
constexpr int16_t GAP = 4; // Entre la copa y el texto

uint32_t startedAt = 0;

void onEnter() {
  startedAt = millis();
  led_fx::play(led_fx::Effect::Wave);
}

void onExit() {
  if (led_fx::current() == led_fx::Effect::Wave) {
    led_fx::stop();
  }
}

// Cualquier botón la cierra; el destello no sale porque la ola está activa,
// así que la respuesta inmediata es que la ola se apaga.
bool onEvent(const Event &event) {
  if (event.type == EventType::ButtonPressed) {
    app_manager::pop();
  }
  return true;
}

void tick() {
  if (millis() - startedAt >= cfg::ui::BOOT_MS) {
    app_manager::pop();
  }
}

// La copa tan grande como quepa sobre el texto, y todo centrado. Abajo, dónde
// está el configurador: así se sabe sin leer el README.
void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  const int16_t line = theme::FONT.lineHeight;
  const int16_t textH = 6 * line; // 2 del evento, 1 en blanco, 3 de la URL
  const int16_t scale =
      constrain(min<int16_t>((area.h - textH - GAP) / theme::ICON_SIZE,
                             area.w / (2 * theme::ICON_SIZE)),
                1, MAX_SCALE);
  const int16_t iconSize = theme::ICON_SIZE * scale;
  int16_t y = area.y + (area.h - iconSize - GAP - textH) / 2;
  theme::drawIcon(fb, area.x + (area.w - iconSize) / 2, y, theme::ICON_TROPHY,
                  scale, gfx::Color::Black);
  y += iconSize + GAP;
  theme::drawCentered(fb, area, y, "Copa BugCon 2026");
  theme::drawCentered(fb, area, y + line, "CDMX · 20-21 nov");
  theme::drawCentered(fb, area, y + 3 * line, "Configúralo por USB en:");
  theme::drawCentered(fb, area, y + 4 * line, cfg::fw::CONFIGURATOR_HOST);
  theme::drawCentered(fb, area, y + 5 * line, cfg::fw::CONFIGURATOR_PATH);
}

} // namespace

const app_manager::App APP = {"boot",  false, onEnter, onExit,
                              onEvent, draw,  tick};

} // namespace boot
