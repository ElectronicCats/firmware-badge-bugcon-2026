/**
 * @file theme.cpp
 * @brief Barras y dibujo de iconos y sprites del tema (el arte está en
 * icons.cpp).
 */
#include "theme.h"

#include <stdlib.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../services/card.h"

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

namespace {
// En el orden de card::teamName(); nullptr = sin logo.
const Sprite *const LOGOS[][card::TEAM_COUNT] = {
    {&SPRITE_VILLA_HARDWARE_96, &SPRITE_VILLA_RF_96, &SPRITE_VILLA_ROOKIE_96,
     &SPRITE_VILLA_OT_96, &SPRITE_VILLA_PAYMENTS_96, &SPRITE_VILLA_BUGBOUNTY_96,
     &SPRITE_VILLA_WOSEC_96, &SPRITE_VILLA_APT_96,
     &SPRITE_VILLA_NACIONHACKER_96, &SPRITE_VILLA_LIVEHACKING_96},
    {&SPRITE_VILLA_HARDWARE_24, &SPRITE_VILLA_RF_24, &SPRITE_VILLA_ROOKIE_24,
     &SPRITE_VILLA_OT_24, &SPRITE_VILLA_PAYMENTS_24, &SPRITE_VILLA_BUGBOUNTY_24,
     &SPRITE_VILLA_WOSEC_24, &SPRITE_VILLA_APT_24,
     &SPRITE_VILLA_NACIONHACKER_24, &SPRITE_VILLA_LIVEHACKING_24},
};
} // namespace

const Sprite *teamLogo(uint8_t team, bool shield) {
  return team < card::TEAM_COUNT ? LOGOS[shield][team] : nullptr;
}

bool villaAvatar(uint8_t team, uint8_t *out) {
  const Sprite *logo = teamLogo(team);
  if (logo == nullptr) {
    return false;
  }
  constexpr int16_t W = cfg::card::AVATAR_WIDTH;
  constexpr int16_t H = cfg::card::AVATAR_HEIGHT;
  memset(out, 0xFF, cfg::card::AVATAR_BYTES); // 1 = blanco
  const int16_t x0 = (W - logo->w) / 2;
  const int16_t y0 = (H - logo->h) / 2;
  const int16_t stride = (logo->w + 7) / 8;
  for (int16_t row = 0; row < logo->h; ++row) {
    for (int16_t col = 0; col < logo->w; ++col) {
      if (logo->ink[row * stride + col / 8] & (0x80 >> (col % 8))) {
        const int16_t x = x0 + col;
        out[(y0 + row) * (W / 8) + x / 8] &= ~(0x80 >> (x % 8));
      }
    }
  }
  return true;
}

void drawCentered(gfx::Framebuffer &fb, const Area &area, int16_t y,
                  const char *text, Color color, const gfx::Font &font) {
  const int16_t width = gfx::Framebuffer::textWidth(text, font);
  fb.drawText(area.x + (area.w - width) / 2, y, text, font, color);
}

// Las dos barras miden lo mismo que la de estado: texto, separador y 1 px de
// aire del lado del contenido.
// Con escudo la barra crece para que quepa (1 px de aire arriba y abajo).
int16_t titleHeight(const Sprite *shield) {
  return shield != nullptr && shield->h + 4 > cfg::ui::BAR_HEIGHT
             ? static_cast<int16_t>(shield->h + 4)
             : cfg::ui::BAR_HEIGHT;
}

Area drawTitle(gfx::Framebuffer &fb, const Area &area, const char *title,
               const Sprite *shield) {
  const int16_t bar = titleHeight(shield);
  const int16_t textY = area.y + (bar - 2 - FONT.lineHeight) / 2;
  if (shield != nullptr) {
    constexpr int16_t GAP = 4; // Del escudo al texto
    const int16_t width =
        shield->w + GAP + gfx::Framebuffer::textWidth(title, FONT);
    const int16_t x = area.x + (area.w - width) / 2;
    drawSprite(fb, x + shield->w / 2, area.y + (bar - 2) / 2, *shield);
    fb.drawText(x + shield->w + GAP, textY, title, FONT, Color::Black);
  } else {
    drawCentered(fb, area, textY, title);
  }
  fb.drawHLine(area.x, area.y + bar - 2, area.w, Color::Black);
  return {area.x, static_cast<int16_t>(area.y + bar), area.w,
          static_cast<int16_t>(area.h - bar)};
}

namespace {
constexpr int16_t KEY_W = 9; // Glifo de la tecla A o B
constexpr int16_t KEY_H = 11;
constexpr int16_t KEY_GAP = 3; // Del glifo a su texto
constexpr int16_t ARROW = 7;   // Flecha de la pista, cuadrada

// La letra de la tecla en blanco sobre un cuadro negro. Es igual en todos los
// cuadros, así que no deja fantasma.
void drawKey(gfx::Framebuffer &fb, int16_t x, int16_t y, const char *letter) {
  fb.fillRect(x, y, KEY_W, KEY_H, Color::Black);
  fb.drawText(x + 2, y + 1, letter, gfx::FONT_6X10, Color::White);
}
} // namespace

Area drawSoftkeys(gfx::Framebuffer &fb, const Area &area, const char *a,
                  const char *b) {
  const int16_t top = area.y + area.h - cfg::ui::BAR_HEIGHT;
  fb.drawHLine(area.x, top + 1, area.w, Color::Black);
  const int16_t textY = top + 2;
  if (a != nullptr) {
    drawKey(fb, area.x + 1, textY, "A");
    fb.drawText(area.x + 1 + KEY_W + KEY_GAP, textY, a, FONT, Color::Black);
  }
  if (b != nullptr) {
    const int16_t key = area.x + area.w - 1 - KEY_W;
    const int16_t width = gfx::Framebuffer::textWidth(b, FONT);
    drawKey(fb, key, textY, "B");
    fb.drawText(key - KEY_GAP - width, textY, b, FONT, Color::Black);
  }
  return {area.x, area.y, area.w,
          static_cast<int16_t>(area.h - cfg::ui::BAR_HEIGHT)};
}

void drawHint(gfx::Framebuffer &fb, const Area &area, int16_t y,
              const char *text) {
  const int16_t width =
      ARROW + KEY_GAP + gfx::Framebuffer::textWidth(text, FONT);
  const int16_t x = area.x + (area.w - width) / 2;
  const int16_t mid = y + FONT.lineHeight / 2 - 1;
  fb.fillRect(x, mid - 1, ARROW - 3, 3, Color::Black); // Asta
  for (int16_t i = 0; i < 4; ++i) {                    // Punta
    fb.drawVLine(x + ARROW - 4 + i, mid - 3 + i, ARROW - 2 * i, Color::Black);
  }
  fb.drawText(x + ARROW + KEY_GAP, y, text, FONT, Color::Black);
}

Area drawFooter(gfx::Framebuffer &fb, const Area &area, const char *message,
                const char *hint, bool arrow) {
  const int16_t line = FONT.lineHeight;
  const int16_t y = area.y + area.h - 2 * line;
  char first[64];
  strlcpy(first, message != nullptr ? message : "", sizeof(first));
  char *second = strchr(first, '\n');
  if (second != nullptr) {
    *second++ = '\0';
    hint = second; // El qué hacer del mensaje va antes que la pista
    arrow = false;
  }
  drawCentered(fb, area, y, first);
  if (hint != nullptr && *hint != '\0') {
    if (arrow) {
      drawHint(fb, area, y + line, hint);
    } else {
      drawCentered(fb, area, y + line, hint);
    }
  }
  return {area.x, area.y, area.w, static_cast<int16_t>(area.h - 2 * line)};
}

void clip(char *text, size_t size, int16_t maxW, const gfx::Font &font) {
  if (gfx::Framebuffer::textWidth(text, font) <= maxW) {
    return;
  }
  const int16_t dots = gfx::Framebuffer::textWidth("...", font);
  size_t length = strlen(text);
  while (length > 0 &&
         (length + 4 > size ||
          gfx::Framebuffer::textWidth(text, font) + dots > maxW)) {
    do { // Sin partir un carácter UTF-8
      --length;
    } while (length > 0 && (static_cast<uint8_t>(text[length]) & 0xC0) == 0x80);
    text[length] = '\0';
  }
  strlcat(text, "...", size);
}

namespace {
constexpr int16_t LIST_PAD = 4; // Del borde al texto, a cada lado
constexpr int16_t LIST_GAP = 6; // Entre el texto de la izquierda y el de la
                                // derecha
// Alto mínimo del bloque de la barra de desplazamiento.
constexpr int16_t SCROLL_MIN_H = 8;

// Renglones que cupieron en la última lista dibujada: la página de ↑/↓
// sostenidos. En pantalla hay una sola lista a la vez.
size_t listPage = 1;

// Barra de desplazamiento en la columna x..x+SCROLLBAR_W-1: pista punteada de
// 1 px y un bloque proporcional a la parte visible de la lista.
void drawScrollbar(gfx::Framebuffer &fb, int16_t x, int16_t y, int16_t h,
                   size_t count, size_t visible, size_t top) {
  const int16_t w = cfg::ui::SCROLLBAR_W;
  for (int16_t dy = 0; dy < h; dy += 2) {
    fb.setPixel(x + w / 2, y + dy, Color::Black);
  }
  int16_t blockH = static_cast<int16_t>(h * visible / count);
  if (blockH < SCROLL_MIN_H) {
    blockH = SCROLL_MIN_H;
  }
  const int16_t blockY =
      y + static_cast<int16_t>((h - blockH) * top / (count - visible));
  fb.fillRect(x, blockY, w, blockH, Color::Black);
}
} // namespace

Area drawList(gfx::Framebuffer &fb, const Area &body, size_t count,
              size_t selected, size_t &top, ListLabel label) {
  const int16_t row = cfg::ui::LIST_ROW_H;
  const size_t visible = body.h >= row ? body.h / row : 1;
  listPage = visible;
  if (selected < top) {
    top = selected;
  } else if (selected >= top + visible) {
    top = selected - visible + 1;
  }
  const bool scrolls = count > visible;
  // Con barra, los renglones dejan su columna y 1 px de aire.
  const int16_t width = scrolls ? body.w - cfg::ui::SCROLLBAR_W - 1 : body.w;
  const int16_t textDy = (row - FONT.lineHeight) / 2;
  for (size_t i = top; i < count && i < top + visible; ++i) {
    const int16_t y = body.y + (i - top) * row;
    Color ink = Color::Black;
    if (i == selected) {
      fb.fillRect(body.x, y, width, row, Color::Black);
      ink = Color::White;
    }
    char right[LIST_RIGHT] = "";
    char left[48];
    strlcpy(left, label(i, right), sizeof(left));
    const int16_t rightW = gfx::Framebuffer::textWidth(right, FONT);
    clip(left, sizeof(left),
         width - 2 * LIST_PAD - (rightW > 0 ? rightW + LIST_GAP : 0), FONT);
    fb.drawText(body.x + LIST_PAD, y + textDy, left, FONT, ink);
    fb.drawText(body.x + width - rightW - LIST_PAD, y + textDy, right, FONT,
                ink);
  }
  const int16_t used = visible * row;
  if (scrolls) {
    drawScrollbar(fb, body.x + body.w - cfg::ui::SCROLLBAR_W, body.y, used,
                  count, visible, top);
  }
  return {body.x, static_cast<int16_t>(body.y + used), body.w,
          static_cast<int16_t>(body.h - used)};
}

bool listEvent(const Event &event, size_t count, size_t &selected) {
  const bool up = event.source == static_cast<uint8_t>(buttons::Id::Up);
  const bool pressed = event.type == EventType::ButtonPressed;
  if ((!pressed && event.type != EventType::ButtonLongPress) || count == 0 ||
      (!up && event.source != static_cast<uint8_t>(buttons::Id::Down))) {
    return false;
  }
  const size_t before = selected;
  if (pressed) {
    selected = (selected + (up ? count - 1 : 1)) % count;
  } else {
    // Sostenido: el resto de la página (al presionar ya se movió uno), sin
    // vuelta, para que se pueda llegar a la primera o a la última. Quedar en
    // el otro extremo solo pasa si la presión dio la vuelta: se deshace.
    const size_t step = listPage > 1 ? listPage - 1 : 1;
    if (selected == (up ? count - 1 : 0)) {
      selected = up ? 0 : count - 1;
    } else {
      selected = up ? (selected > step ? selected - step : 0)
                    : (selected + step < count ? selected + step : count - 1);
    }
  }
  if (selected != before) {
    app_manager::invalidate();
  }
  return true;
}

} // namespace theme
