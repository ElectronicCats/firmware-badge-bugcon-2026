/**
 * @file home.cpp
 * @brief Pantalla de reposo provisional.
 */
#include "home.h"

#include "../peripherals/buttons.h"

namespace home {
namespace {

using gfx::Color;

void centered(gfx::Framebuffer &fb, const app_manager::Area &area, int16_t y,
              const char *text) {
  const int16_t width = gfx::Framebuffer::textWidth(text, gfx::FONT_6X10);
  fb.drawText(area.x + (area.w - width) / 2, y, text, gfx::FONT_6X10,
              Color::Black);
}

void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  centered(fb, area, area.y + 4, "Copa BugCon 2026");
  centered(fb, area, area.y + 18, "CDMX");
  centered(fb, area, area.y + area.h - 10, "A: Menú");
}

bool onEvent(const Event &event) {
  if (event.type == EventType::ButtonPressed &&
      event.source == static_cast<uint8_t>(buttons::Id::A)) {
    return app_manager::open("menu");
  }
  return false;
}

} // namespace

const app_manager::App APP = {"home",  true, nullptr, nullptr,
                              onEvent, draw, nullptr};

} // namespace home
