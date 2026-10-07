/**
 * @file home.cpp
 * @brief Pantalla de reposo provisional.
 */
#include "home.h"

#include "../peripherals/buttons.h"
#include "../ui/theme.h"

namespace home {
namespace {

void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  theme::drawSoftkeys(fb, area, "Menú", nullptr);
  theme::drawCentered(fb, area, area.y + 4, "Copa BugCon 2026");
  theme::drawCentered(fb, area, area.y + 18, "CDMX");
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
