/**
 * @file about.cpp
 * @brief Pantalla "Acerca de".
 */
#include "about.h"

#include <Arduino.h>
#include <esp_mac.h>

#include "../config/badge_config.h"
#include "../services/challenge_engine.h"
#include "../ui/theme.h"

namespace about {
namespace {

using gfx::Color;

char mac[18] = "";

void onEnter() {
  uint8_t bytes[6] = {};
  esp_read_mac(bytes, ESP_MAC_WIFI_STA); // La misma que reporta esptool
  snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", bytes[0],
           bytes[1], bytes[2], bytes[3], bytes[4], bytes[5]);
}

void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  const gfx::Font &font = theme::FONT;
  char version[16];
  snprintf(version, sizeof(version), "fw %s", cfg::fw::VERSION);
  fb.drawText(area.x, area.y, cfg::fw::NAME, font, Color::Black);
  fb.drawText(area.x, area.y + font.lineHeight, version, font, Color::Black);
  fb.drawText(area.x, area.y + 2 * font.lineHeight, mac, font, Color::Black);
  fb.drawText(area.x, area.y + 4 * font.lineHeight, cfg::fw::LICENSE, font,
              Color::Black);
  fb.drawText(area.x, area.y + 5 * font.lineHeight, cfg::fw::SOURCE, font,
              Color::Black);
  // Etapa 1 de N3: el texto cifrado del vestidor (≤ 10 renglones de ≤ 40)
  // debajo de SOURCE, que ocupa 2 renglones.
  const char *cipher = challenge_engine::cipher();
  if (cipher != nullptr) {
    fb.drawText(area.x, area.y + 7 * font.lineHeight + 2, cipher,
                gfx::FONT_5X8, Color::Black);
  }
  theme::drawSoftkeys(fb, area, nullptr, "Atrás");
}

} // namespace

const app_manager::App APP = {"about", true, onEnter, nullptr,
                              nullptr, draw, nullptr};

} // namespace about
