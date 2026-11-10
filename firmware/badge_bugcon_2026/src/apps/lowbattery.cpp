/**
 * @file lowbattery.cpp
 * @brief Aviso "Cambia las pilas" sobre el gafete.
 */
#include "lowbattery.h"

#include "../services/power.h"
#include "../ui/theme.h"
#include "../utils/log.h"

namespace lowbattery {
namespace {

using app_manager::Area;
using gfx::Color;

constexpr int16_t MARGIN = 12; // Del recuadro al borde del panel
constexpr int16_t BORDER = 3;

void draw(gfx::Framebuffer &fb, const Area &area) {
  // El gafete (la raíz) de fondo: es lo que se queda si el aviso se pierde.
  const app_manager::App *root = app_manager::at(0);
  if (root != nullptr && root->draw != nullptr) {
    root->draw(fb, area);
  }
  const Area box = {static_cast<int16_t>(area.x + MARGIN),
                    static_cast<int16_t>(area.y + area.h / 3),
                    static_cast<int16_t>(area.w - 2 * MARGIN),
                    static_cast<int16_t>(area.h / 3)};
  fb.fillRect(box.x, box.y, box.w, box.h, Color::White);
  for (int16_t i = 0; i < BORDER; ++i) {
    fb.drawRect(box.x + i, box.y + i, box.w - 2 * i, box.h - 2 * i,
                Color::Black);
  }
  const int16_t hintH = theme::FONT.lineHeight;
  theme::drawBigText(fb,
                     {static_cast<int16_t>(box.x + 2 * BORDER),
                      static_cast<int16_t>(box.y + BORDER),
                      static_cast<int16_t>(box.w - 4 * BORDER),
                      static_cast<int16_t>(box.h - 2 * BORDER - hintH - 2)},
                     "Cambia las pilas");
  theme::drawCentered(fb, box, box.y + box.h - BORDER - hintH - 2,
                      "Un botón despierta");
}

} // namespace

const app_manager::App APP = {"pilas",  false, nullptr, nullptr,
                              nullptr, draw,  nullptr};

void sleepNow() {
  LOG_W("pilas", "pilas bajas: aviso y deep sleep");
  app_manager::push(APP);
  app_manager::showNow();
  power::deepSleepNow(0);
}

} // namespace lowbattery
