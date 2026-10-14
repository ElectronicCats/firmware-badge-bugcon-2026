/**
 * @file theme.cpp
 * @brief Barras y dibujo de iconos y sprites del tema (el arte está en
 * icons.cpp).
 */
#include "theme.h"

#include <stdlib.h>
#include <string.h>

#include "../config/badge_config.h"

namespace theme {

using app_manager::Area;
using gfx::Color;

const gfx::Font &FONT = gfx::FONT_6X12;

namespace {
// De mayor a menor: fitFont() se queda con la primera que cabe.
const gfx::Font *const DISPLAY_FONTS[] = {
    &gfx::FONT_16X32B, &gfx::FONT_14X28B, &gfx::FONT_12X24B,
    &gfx::FONT_10X20B, &gfx::FONT_8X16B,
};
} // namespace

const gfx::Font &fitFont(const char *text, int16_t maxW, int16_t maxH) {
  int16_t lines = 1;
  for (const char *p = text; *p != '\0'; ++p) {
    lines += *p == '\n';
  }
  for (const gfx::Font *font : DISPLAY_FONTS) {
    if (lines * font->lineHeight <= maxH &&
        gfx::Framebuffer::textWidth(text, *font) <= maxW) {
      return *font;
    }
  }
  return FONT;
}

namespace {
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
} // namespace

void drawBigText(gfx::Framebuffer &fb, const Area &box, const char *source) {
  char text[64];
  strlcpy(text, source, sizeof(text));
  const gfx::Font *font = &fitFont(text, box.w, box.h);
  const char *second = nullptr; // Segundo renglón
  const int cut = splitPoint(text);
  if (cut >= 0) {
    text[cut] = '\n';
    const gfx::Font &split = fitFont(text, box.w, box.h);
    text[cut] = ' ';
    if (split.lineHeight > font->lineHeight) {
      font = &split;
      text[cut] = '\0';
      second = text + cut + 1;
    }
  }
  const int16_t lines = second != nullptr ? 2 : 1;
  const int16_t y = box.y + (box.h - lines * font->lineHeight) / 2;
  drawCentered(fb, box, y, text, Color::Black, *font);
  if (second != nullptr) {
    drawCentered(fb, box, y + font->lineHeight, second, Color::Black, *font);
  }
}

void drawIcon(gfx::Framebuffer &fb, int16_t x, int16_t y, const Icon &icon,
              int16_t scale, Color color) {
  for (int16_t row = 0; row < ICON_SIZE; ++row) {
    for (int16_t col = 0; col < ICON_SIZE; ++col) {
      if (icon.rows[row] & (0x8000u >> col)) {
        fb.fillRect(x + col * scale, y + row * scale, scale, scale, color);
      }
    }
  }
}

void drawSprite(gfx::Framebuffer &fb, int16_t cx, int16_t cy,
                const Sprite &sprite) {
  const int16_t x = cx - sprite.w / 2;
  const int16_t y = cy - sprite.h / 2;
  if (sprite.paper != nullptr) {
    fb.drawBitmap(x, y, sprite.paper, sprite.w, sprite.h, Color::White);
  }
  fb.drawBitmap(x, y, sprite.ink, sprite.w, sprite.h, Color::Black);
}

void drawCentered(gfx::Framebuffer &fb, const Area &area, int16_t y,
                  const char *text, Color color, const gfx::Font &font) {
  const int16_t width = gfx::Framebuffer::textWidth(text, font);
  fb.drawText(area.x + (area.w - width) / 2, y, text, font, color);
}

// Las dos barras miden lo mismo que la de estado: texto, separador y 1 px de
// aire del lado del contenido.
Area drawTitle(gfx::Framebuffer &fb, const Area &area, const char *title) {
  drawCentered(fb, area, area.y, title);
  fb.drawHLine(area.x, area.y + cfg::ui::BAR_HEIGHT - 2, area.w, Color::Black);
  return {area.x, static_cast<int16_t>(area.y + cfg::ui::BAR_HEIGHT), area.w,
          static_cast<int16_t>(area.h - cfg::ui::BAR_HEIGHT)};
}

Area drawSoftkeys(gfx::Framebuffer &fb, const Area &area, const char *a,
                  const char *b) {
  const int16_t top = area.y + area.h - cfg::ui::BAR_HEIGHT;
  fb.drawHLine(area.x, top + 1, area.w, Color::Black);
  const int16_t textY = top + 2;
  if (a != nullptr) {
    fb.drawText(area.x + 1, textY, a, FONT, Color::Black);
  }
  if (b != nullptr) {
    const int16_t width = gfx::Framebuffer::textWidth(b, FONT);
    fb.drawText(area.x + area.w - width - 1, textY, b, FONT, Color::Black);
  }
  return {area.x, area.y, area.w,
          static_cast<int16_t>(area.h - cfg::ui::BAR_HEIGHT)};
}

} // namespace theme
