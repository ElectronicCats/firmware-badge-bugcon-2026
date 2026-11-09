/**
 * @file card_face.cpp
 * @brief Nickname, avatar, posición, rareza y estadísticas de una estampa.
 */
#include "card_face.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "theme.h"

namespace card_face {
namespace {

using app_manager::Area;
using gfx::Color;

constexpr int16_t AVATAR_W = cfg::card::AVATAR_WIDTH;
constexpr int16_t AVATAR_H = cfg::card::AVATAR_HEIGHT;
constexpr int16_t AVATAR_ROW_BYTES = (AVATAR_W + 7) / 8;
// Más chico que esto no se distingue: mejor más espacio para el nickname.
constexpr int16_t AVATAR_MIN = 24;

bool avatarWhite(const uint8_t *avatar, int16_t x, int16_t y) {
  return avatar[y * AVATAR_ROW_BYTES + x / 8] & (0x80 >> (x % 8));
}

void formatStats(const uint8_t *stats, const char *sep, char *out,
                 size_t size) {
  size_t n = 0;
  for (uint8_t s = 0; s < card::STAT_COUNT && n < size; ++s) {
    n += snprintf(out + n, size - n, "%s%s%s%u", s > 0 ? " " : "",
                  card::statName(s), sep, stats[s]);
  }
}

} // namespace

void drawAvatar(gfx::Framebuffer &fb, int16_t x, int16_t y, int16_t side,
                const uint8_t *avatar) {
  const int16_t w = min(side, AVATAR_W);
  const int16_t h = min(side, AVATAR_H);
  x += (side - w) / 2;
  y += (side - h) / 2;
  for (int16_t dy = 0; dy < h; ++dy) {
    const int16_t y0 = dy * AVATAR_H / h;
    const int16_t y1 = max<int16_t>(y0 + 1, (dy + 1) * AVATAR_H / h);
    for (int16_t dx = 0; dx < w; ++dx) {
      const int16_t x0 = dx * AVATAR_W / w;
      const int16_t x1 = max<int16_t>(x0 + 1, (dx + 1) * AVATAR_W / w);
      int16_t white = 0;
      for (int16_t sy = y0; sy < y1; ++sy) {
        for (int16_t sx = x0; sx < x1; ++sx) {
          white += avatarWhite(avatar, sx, sy);
        }
      }
      if (2 * white < (x1 - x0) * (y1 - y0)) {
        fb.setPixel(x + dx, y + dy, Color::Black);
      }
    }
  }
}

const gfx::Font &statsLine(const uint8_t *stats, int16_t maxW, char *out,
                           size_t size) {
  const gfx::Font *const fonts[] = {&theme::FONT, &gfx::FONT_5X8};
  const char *const separators[] = {" ", ""};
  const uint8_t widest[card::STAT_COUNT] = {99, 99, 99, 99};
  for (const gfx::Font *font : fonts) {
    for (const char *sep : separators) {
      formatStats(widest, sep, out, size);
      if (gfx::Framebuffer::textWidth(out, *font) <= maxW) {
        formatStats(stats, sep, out, size);
        return *font;
      }
    }
  }
  formatStats(stats, "", out, size);
  return gfx::FONT_5X8;
}

void draw(gfx::Framebuffer &fb, const Area &area, const card::Card &c,
          const uint8_t *avatar, const gfx::Font &nickFont) {
  // Las especiales no tienen estadísticas: al pie va su descripción
  // (campo handle).
  char stats[40];
  const gfx::Font *statsFont = &theme::FONT;
  if (c.type == card::ATTENDEE) {
    statsFont = &statsLine(c.stats, area.w - 2, stats, sizeof(stats));
  } else {
    const size_t length = strnlen(c.handle, card::HANDLE_BYTES);
    memcpy(stats, c.handle, length);
    stats[length] = '\0';
    if (gfx::Framebuffer::textWidth(stats, *statsFont) > area.w - 2) {
      statsFont = &gfx::FONT_5X8;
    }
  }
  int16_t bottom = area.y + area.h - statsFont->lineHeight;
  theme::drawCentered(fb, area, bottom, stats, Color::Black, *statsFont);

  char info[40];
  const char *position = card::positionName(c.position);
  const char *rarity = card::rarityName(c.rarity);
  rarity = rarity != nullptr ? rarity : "";
  if (position != nullptr) {
    snprintf(info, sizeof(info), "%s · %s", position, rarity);
  } else {
    snprintf(info, sizeof(info), "%s", rarity);
  }
  // Con logo, el escudo de la villa a la izquierda de la posición, como en
  // una estampa de fútbol; el renglón crece al alto del escudo.
  const theme::Sprite *shield = theme::teamLogo(c.team, true);
  if (shield == nullptr) {
    bottom -= theme::FONT.lineHeight;
    theme::drawCentered(fb, area, bottom, info);
  } else {
    constexpr int16_t SIDE = theme::LOGO_SHIELD;
    constexpr int16_t GAP = 4;
    bottom -= SIDE;
    const int16_t x =
        area.x +
        (area.w - SIDE - GAP - gfx::Framebuffer::textWidth(info, theme::FONT)) /
            2;
    theme::drawSprite(fb, x + SIDE / 2, bottom + SIDE / 2, *shield);
    fb.drawText(x + SIDE + GAP, bottom + (SIDE - theme::FONT.lineHeight) / 2,
                info, theme::FONT, Color::Black);
  }

  char nick[card::NICK_BYTES + 1];
  const size_t length = strnlen(c.nickname, card::NICK_BYTES);
  memcpy(nick, c.nickname, length);
  nick[length] = '\0';

  // Franja del nickname, con el avatar a la izquierda: a lo más la mitad y
  // dejando que el nickname quepa al menos con nickFont.
  Area band = {static_cast<int16_t>(area.x + 2), area.y,
               static_cast<int16_t>(area.w - 4),
               static_cast<int16_t>(bottom - area.y)};
  const int16_t nickW = gfx::Framebuffer::textWidth(nick, nickFont);
  const int16_t side =
      min<int16_t>(min<int16_t>(max(AVATAR_W, AVATAR_H), band.h),
                   min<int16_t>(band.w / 2, band.w - 2 - nickW));
  if (avatar != nullptr && side >= AVATAR_MIN) {
    drawAvatar(fb, band.x, band.y + (band.h - side) / 2, side, avatar);
    band.x += side + 2;
    band.w -= side + 2;
  }
  theme::drawBigText(fb, band, nick);
}

} // namespace card_face
