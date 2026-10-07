/**
 * @file home.cpp
 * @brief Gafete (F2.11): la pantalla de reposo.
 *
 * De arriba abajo, como una estampa:
 *  - franja negra con la selección ("Copa BugCon 2026" si no hay);
 *  - el nickname con la fuente más grande que quepa (theme::fitFont), en dos
 *    renglones si así cabe una más grande (p. ej. con el panel de pie);
 *  - al pie, la posición a la izquierda y el dorsal a la derecha (si hay).
 *
 * Todo sale del área, así que sirve en la OLED y en el panel de D-03, acostado
 * o de pie. Sin barra de estado ni animaciones: es la imagen que se queda en
 * la e-paper al dormir o apagar, y no debe mostrar nada que caduque (hora,
 * batería). Los datos vienen de services/card.
 */
#include "home.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../peripherals/buttons.h"
#include "../services/card.h"
#include "../ui/theme.h"

namespace home {
namespace {

using app_manager::Area;
using gfx::Color;

constexpr const char *EVENT = "Copa BugCon 2026";
constexpr int16_t MARGIN = 2; // A los lados del texto

// Índice del espacio más cercano a la mitad, o -1 si no hay.
int splitPoint(const char *text) {
  const int length = strlen(text);
  int best = -1;
  for (int i = 1; i < length - 1; ++i) {
    if (text[i] == ' ' &&
        (best < 0 || abs(2 * i - length) < abs(2 * best - length))) {
      best = i;
    }
  }
  return best;
}

void drawNickname(gfx::Framebuffer &fb, const Area &box) {
  char text[card::NICK_BYTES + 1];
  card::nickname(text, sizeof(text));
  const gfx::Font *font = &theme::fitFont(text, box.w, box.h);
  const char *second = nullptr; // Segundo renglón
  const int cut = splitPoint(text);
  if (cut >= 0) {
    text[cut] = '\n';
    const gfx::Font &split = theme::fitFont(text, box.w, box.h);
    text[cut] = ' ';
    if (split.lineHeight > font->lineHeight) {
      font = &split;
      text[cut] = '\0';
      second = text + cut + 1;
    }
  }
  const int16_t lines = second != nullptr ? 2 : 1;
  const int16_t y = box.y + (box.h - lines * font->lineHeight) / 2;
  theme::drawCentered(fb, box, y, text, Color::Black, *font);
  if (second != nullptr) {
    theme::drawCentered(fb, box, y + font->lineHeight, second, Color::Black,
                        *font);
  }
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  const card::Card &mine = card::get();
  const gfx::Font &font = theme::FONT;
  const int16_t bar = cfg::ui::BAR_HEIGHT;

  // Selección: franja negra arriba, como el frente de la playera.
  const char *team = card::teamName(mine.team);
  fb.fillRect(area.x, area.y, area.w, bar, Color::Black);
  theme::drawCentered(fb, area, area.y + 1, team != nullptr ? team : EVENT,
                      Color::White);

  // Posición y dorsal al pie.
  int16_t bottom = area.y + area.h;
  const char *position = card::positionName(mine.position);
  if (position != nullptr || mine.badgeNo != 0) {
    bottom -= bar;
    fb.drawHLine(area.x, bottom + 1, area.w, Color::Black);
    if (position != nullptr) {
      fb.drawText(area.x + MARGIN, bottom + 2, position, font, Color::Black);
    }
    if (mine.badgeNo != 0) {
      char number[8];
      snprintf(number, sizeof(number), "#%u", mine.badgeNo);
      const int16_t width = gfx::Framebuffer::textWidth(number, font);
      fb.drawText(area.x + area.w - MARGIN - width, bottom + 2, number, font,
                  Color::Black);
    }
  }

  const int16_t top = area.y + bar;
  drawNickname(fb, {static_cast<int16_t>(area.x + MARGIN), top,
                    static_cast<int16_t>(area.w - 2 * MARGIN),
                    static_cast<int16_t>(bottom - top)});
}

// A abre el menú al SOLTARLO: así A+B (en cualquier orden) es el modo rápido
// de intercambio por IR (F3.5) sin abrir antes el menú. El LED de A responde
// al presionar (app_manager), así que no se siente más lento.
bool menuArmed = false;

bool onEvent(const Event &event) {
  using buttons::Id;
  const bool isA = event.source == static_cast<uint8_t>(Id::A);
  const bool isB = event.source == static_cast<uint8_t>(Id::B);
  if (event.type == EventType::ButtonPressed && (isA || isB) &&
      app_manager::isHeld(isA ? Id::B : Id::A)) {
    menuArmed = false;
    return app_manager::open("irxchg");
  }
  if (event.type == EventType::ButtonPressed && isA) {
    menuArmed = true;
    return true;
  }
  if (event.type == EventType::ButtonReleased && isA && menuArmed) {
    menuArmed = false;
    return app_manager::open("menu");
  }
  return false;
}

} // namespace

const app_manager::App APP = {"home",  false, nullptr, nullptr,
                              onEvent, draw,  nullptr};

} // namespace home
