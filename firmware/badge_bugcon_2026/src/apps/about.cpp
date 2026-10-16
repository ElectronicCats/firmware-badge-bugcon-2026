/**
 * @file about.cpp
 * @brief Pantalla "Acerca de".
 *
 * El contenido (datos del firmware, el texto cifrado de N3 y el logo) es más
 * alto que la pantalla: Arriba/Abajo lo recorren. Solo se dibujan los
 * renglones que caben completos entre la barra de estado y los softkeys; el
 * logo se recorta por filas.
 */
#include "about.h"

#include <Arduino.h>
#include <esp_mac.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../services/challenge_engine.h"
#include "../ui/theme.h"

namespace about {
namespace {

using buttons::Id;
using gfx::Color;

char mac[18] = "";
int16_t scroll = 0;    // px del contenido arriba de la ventana
int16_t maxScroll = 0; // Lo calcula draw() con el alto del contenido

// Ventana visible en coordenadas de pantalla, para la draw() en curso.
int16_t viewTop = 0;
int16_t viewBottom = 0;

/**
 * Dibuja `text` renglón por renglón con su parte superior en y (coordenada
 * del contenido) y regresa la y debajo del último. Los renglones que no caben
 * completos en la ventana no se dibujan.
 */
int16_t drawLines(gfx::Framebuffer &fb, int16_t x, int16_t y, const char *text,
                  const gfx::Font &font) {
  char line[48];
  while (true) {
    const char *end = strchr(text, '\n');
    const size_t len = end != nullptr ? end - text : strlen(text);
    const int16_t top = viewTop + y - scroll;
    if (top >= viewTop && top + font.lineHeight <= viewBottom) {
      const size_t n = min(len, sizeof(line) - 1);
      memcpy(line, text, n);
      line[n] = '\0';
      fb.drawText(x, top, line, font, Color::Black);
    }
    y += font.lineHeight;
    if (end == nullptr) {
      return y;
    }
    text = end + 1;
  }
}

/** Tinta del logo centrada en x, recortada a la ventana. */
void drawLogo(gfx::Framebuffer &fb, int16_t cx, int16_t y) {
  const theme::Sprite &logo = theme::SPRITE_LOGO;
  const int16_t top = viewTop + y - scroll;
  const int16_t skip = max(0, viewTop - top);
  const int16_t rows = min<int16_t>(logo.h, viewBottom - top) - skip;
  if (rows > 0) {
    fb.drawBitmap(cx - logo.w / 2, top + skip,
                  logo.ink + skip * ((logo.w + 7) / 8), logo.w, rows,
                  Color::Black);
  }
}

void onEnter() {
  scroll = 0;
  uint8_t bytes[6] = {};
  esp_read_mac(bytes, ESP_MAC_WIFI_STA); // La misma que reporta esptool
  snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", bytes[0],
           bytes[1], bytes[2], bytes[3], bytes[4], bytes[5]);
}

void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  const gfx::Font &font = theme::FONT;
  const app_manager::Area view =
      theme::drawSoftkeys(fb, area, nullptr, "Atrás");
  viewTop = view.y;
  viewBottom = view.y + view.h;

  char version[16];
  snprintf(version, sizeof(version), "fw %s", cfg::fw::VERSION);
  int16_t y = drawLines(fb, area.x, 0, cfg::fw::NAME, font);
  y = drawLines(fb, area.x, y, version, font);
  y = drawLines(fb, area.x, y, mac, font);
  y = drawLines(fb, area.x, y + font.lineHeight, cfg::fw::LICENSE, font);
  y = drawLines(fb, area.x, y, cfg::fw::SOURCE, font);
  // Etapa 1 de N3: el texto cifrado del vestidor (≤ 10 renglones de ≤ 40).
  const char *cipher = challenge_engine::cipher();
  if (cipher != nullptr) {
    y = drawLines(fb, area.x, y + font.lineHeight + 2, cipher, gfx::FONT_5X8);
  }
  // El logo a tamaño completo, centrado al final.
  y += 6;
  drawLogo(fb, area.x + area.w / 2, y);
  maxScroll = max(0, y + theme::SPRITE_LOGO.h + 2 - view.h);
}

bool onEvent(const Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
  if (id != Id::Up && id != Id::Down) {
    return false;
  }
  // Media pantalla por botón: dos Abajo llegan al logo.
  const int16_t step = (viewBottom - viewTop) / 2;
  const int16_t next =
      constrain(scroll + (id == Id::Down ? step : -step), 0, maxScroll);
  if (next != scroll) {
    scroll = next;
    app_manager::invalidate();
  }
  return true;
}

} // namespace

const app_manager::App APP = {"about", true, onEnter, nullptr,
                              onEvent, draw, nullptr};

} // namespace about
