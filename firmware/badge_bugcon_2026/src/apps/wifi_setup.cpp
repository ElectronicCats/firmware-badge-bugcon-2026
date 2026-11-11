/**
 * @file wifi_setup.cpp
 * @brief Pantalla de la sesión Wi-Fi: QR, datos de la red, tiempo restante y
 *        la dirección de la página.
 */
#include "wifi_setup.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../gfx/qr.h"
#include "../peripherals/buttons.h"
#include "../services/battery.h"
#include "../services/power.h"
#include "../services/wifi_config.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"

namespace wifi_setup {
namespace {

using app_manager::Area;
using gfx::Color;

enum State : uint8_t { WAITING, JOINED, SAVED };

State state() {
  if (wifi_config::saves() > 0) {
    return SAVED;
  }
  return wifi_config::clients() > 0 ? JOINED : WAITING;
}

// Segundos que se muestran: redondeados hacia arriba al paso, para que la
// pantalla cambie cada COUNTDOWN_STEP_MS y no cada segundo.
uint32_t shownSeconds() {
  constexpr uint32_t step = cfg::wifi::COUNTDOWN_STEP_MS;
  return (wifi_config::remainingMs() + step - 1) / step * step / 1000;
}

bool failed = false;     // start() falló: solo el aviso y B
bool lowBattery = false; // Pilas casi agotadas y sin USB: no se abre el AP
uint32_t drawnKey = 0;   // Estado y segundos de lo que hay en pantalla
gfx::qr::Code qrCode;    // Codificar tarda 12-96 ms: solo si cambia el texto
char qrEncoded[64] = ""; // Texto de qrCode

// Texto del QR: unirse a la red o, ya unido, abrir la página. SSID y
// contraseña salen de alfabetos sin \ ; , : " (cfg::wifi), así que no hay
// que escaparlos.
void qrText(char *text, size_t size) {
  if (state() == WAITING) {
    snprintf(text, size, "WIFI:T:WPA;S:%s;P:%s;;", wifi_config::ssid(),
             wifi_config::password());
  } else {
    snprintf(text, size, "http://%s/", cfg::wifi::ADDRESS);
  }
}

void onEnter() {
  // El AP gasta decenas de mA: con el último nivel y sin USB no se abre (con
  // USB el host alimenta). Es un aviso, no un error: por USB sigue la
  // configuración.
  lowBattery = battery::level() == 0 && !power::usbPresent(0);
  failed = !lowBattery && !wifi_config::start();
  drawnKey = 0;
  qrEncoded[0] = '\0';
}

void onExit() { wifi_config::stop(); }

void drawFailed(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Wi-Fi");
  body = theme::drawSoftkeys(fb, body, "Reintentar", "Atrás");
  const int16_t line = theme::FONT.lineHeight;
  const int16_t y = body.y + (body.h - 2 * line) / 2;
  theme::drawCentered(fb, body, y, "No se pudo encender");
  theme::drawCentered(fb, body, y + line, "el Wi-Fi del badge");
}

void drawLowBattery(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Wi-Fi");
  body = theme::drawSoftkeys(fb, body, nullptr, "Atrás");
  const int16_t line = theme::FONT.lineHeight;
  const int16_t y = body.y + (body.h - 3 * line) / 2;
  theme::drawCentered(fb, body, y, "Pilas casi agotadas");
  theme::drawCentered(fb, body, y + line, "Cámbialas o conecta");
  theme::drawCentered(fb, body, y + 2 * line, "el USB para el Wi-Fi");
}

// Solo tras un fallo: A lo intenta otra vez. Con la estampa ya guardada, B
// ("Listo") va al gafete actualizado, como al terminar la sesión.
bool onEvent(const Event &event) {
  if (!failed && state() == SAVED && event.type == EventType::ButtonPressed &&
      event.source == static_cast<uint8_t>(buttons::Id::B)) {
    app_manager::popToRoot();
    return true;
  }
  if (lowBattery || !failed || event.type != EventType::ButtonPressed ||
      event.source != static_cast<uint8_t>(buttons::Id::A)) {
    return false;
  }
  onEnter();
  app_manager::invalidate();
  return true;
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  if (lowBattery) {
    drawLowBattery(fb, area);
    return;
  }
  if (failed) {
    drawFailed(fb, area);
    return;
  }
  const State now = state();
  char text[sizeof(qrEncoded)];
  qrText(text, sizeof(text));
  if (strcmp(text, qrEncoded) != 0) {
    gfx::qr::encode(text, gfx::qr::Ecc::Medium, qrCode); // Vacío si no cabe
    strcpy(qrEncoded, text);
  }
  static const char *const TITLES[] = {"Escanea el QR", "Abre la página",
                                       "¡Guardada!"};
  Area body = theme::drawTitle(fb, area, TITLES[now]);
  const gfx::Font &font = theme::FONT;
  // Teclas solo si quedan el QR a 1 px, los 3 renglones de texto y la ayuda.
  const int16_t needed =
      max<int16_t>(qrCode.size + 2 * gfx::qr::QUIET_ZONE, 3 * font.lineHeight) +
      font.lineHeight;
  if (body.h - cfg::ui::BAR_HEIGHT >= needed) {
    body = theme::drawSoftkeys(fb, body, nullptr,
                               now == SAVED ? "Listo" : "Cancelar");
  }

  // Ayuda al pie para quien ya se unió y el teléfono no abrió la página.
  body.h -= font.lineHeight;
  if (now == JOINED) {
    char help[40];
    snprintf(help, sizeof(help), "Abre %s en el navegador", cfg::wifi::ADDRESS);
    theme::drawCentered(fb, body, body.y + body.h, help);
  }

  // Datos de la red a la derecha, por si la cámara no lee el QR.
  char time[16] = "";
  if (now != SAVED) {
    const unsigned long s = shownSeconds();
    snprintf(time, sizeof(time), "Quedan %lu:%02lu", s / 60, s % 60);
  }
  const char *const lines[] = {wifi_config::ssid(), wifi_config::password(),
                               time};
  int16_t textW = 0;
  for (const char *line : lines) {
    textW = max(textW, gfx::Framebuffer::textWidth(line, font));
  }
  const int16_t textX = body.x + body.w - textW - 1;
  int16_t y = body.y + (body.h - 3 * font.lineHeight) / 2;
  for (const char *line : lines) {
    fb.drawText(textX, y, line, font, Color::Black);
    y += font.lineHeight;
  }
  const Area left = {body.x, body.y, static_cast<int16_t>(textX - body.x - 1),
                     body.h};
  if (gfx::qr::draw(fb, qrCode, left.x, left.y, left.w, left.h) == 0) {
    theme::drawCentered(fb, left, left.y + (left.h - font.lineHeight) / 2,
                        "Sin QR");
  }
}

void tick() {
  if (failed || lowBattery) {
    return;
  }
  if (!wifi_config::active()) {
    // Fin de la sesión: con la estampa guardada, al gafete ya actualizado.
    if (wifi_config::saves() > 0) {
      app_manager::popToRoot();
    } else {
      app_manager::pop();
    }
    return;
  }
  app_manager::holdOpen(); // El usuario está en el teléfono
  const State now = state();
  const uint32_t key = (shownSeconds() << 2) | now;
  if (key != drawnKey) {
    if (now == SAVED && (drawnKey & 3) != SAVED) {
      led_fx::play(led_fx::Effect::Goal);
    }
    drawnKey = key;
    app_manager::invalidate();
  }
}

} // namespace

// Sin barra de estado: deja más lugar al QR.
const app_manager::App APP = {"wifi",  true, onEnter, onExit,
                              onEvent, draw, tick};

} // namespace wifi_setup
