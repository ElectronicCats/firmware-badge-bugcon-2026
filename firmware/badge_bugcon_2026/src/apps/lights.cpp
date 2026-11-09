/**
 * @file lights.cpp
 * @brief App de luces de N1: colores por villa, ola, apagar y porra.
 */
#include "lights.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../peripherals/buttons.h"
#include "../sensors/accelerometer.h"
#include "../services/card.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"

namespace lights {
namespace {

using buttons::Id;

// Color de cada villa, en el orden de card::teamName(): Hardware, RF,
// Rookie, OT, Payments, BugBounty, WoSec, APT, Chaviza, Nación Hacker, Live
// Hacking.
constexpr leds::Color COLORS[] = {{0, 255, 0},   {255, 200, 0},   {0, 255, 200},
                                  {255, 96, 0},  {0, 64, 255},    {255, 0, 0},
                                  {160, 0, 255}, {255, 255, 255}, {255, 0, 96},
                                  {160, 255, 0}, {255, 0, 255}};
constexpr size_t COUNT = sizeof(COLORS) / sizeof(COLORS[0]);
static_assert(COUNT == card::TEAM_COUNT, "un color por villa");

constexpr const char *HELP[] = {"Flechas: villa", "Sacude: porra",
                                "Mantén B: salir"};
constexpr int16_t MARGIN = 2;

size_t selected = 0;
bool chosen = false;  // Ya se eligió un color en esta visita
bool touched = false; // Ya se presionó A o B: el titular ya no pide un botón
// Lo que pidió el último botón (Fill, Wave o None): vuelve tras un gol o un tap
led_fx::Effect keep = led_fx::Effect::None;
uint8_t hits = 0; // Lecturas seguidas sobre SHAKE_MG
uint32_t lastHitAt = 0;
uint32_t polledAt = 0;

void onEnter() {
  const uint8_t team = card::get().team;
  selected = team < COUNT ? team : 0; // Empieza por mi villa
  chosen = false;
  touched = false;
  keep = led_fx::Effect::None;
}

// Al salir apaga lo suyo; un gol (porra o aviso) termina solo.
void onExit() {
  const led_fx::Effect fx = led_fx::current();
  if (fx == led_fx::Effect::Fill || fx == led_fx::Effect::Wave) {
    led_fx::stop();
  }
}

void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  app_manager::Area body = theme::drawTitle(fb, area, "Luces");
  body = theme::drawSoftkeys(fb, body, "Ola", "Apagar");
  const int16_t line = theme::FONT.lineHeight;
  body.h -= static_cast<int16_t>(sizeof(HELP) / sizeof(HELP[0])) * line;
  int16_t y = body.y + body.h;
  for (const char *text : HELP) {
    theme::drawCentered(fb, body, y, text);
    y += line;
  }
  const char *team = chosen ? card::teamName(selected) : nullptr;
  const char *headline =
      touched ? "Prueba las flechas" : "Presiona cualquier botón";
  app_manager::Area text = {static_cast<int16_t>(body.x + MARGIN), body.y,
                            static_cast<int16_t>(body.w - 2 * MARGIN), body.h};
  // El logo de la villa arriba de su nombre.
  const theme::Sprite *logo = chosen ? theme::teamLogo(selected) : nullptr;
  if (logo != nullptr) {
    theme::drawSprite(fb, body.x + body.w / 2, body.y + theme::LOGO_BIG / 2,
                      *logo);
    text.y += theme::LOGO_BIG;
    text.h -= theme::LOGO_BIG;
  }
  theme::drawBigText(fb, text, team != nullptr ? team : headline);
}

bool onEvent(const Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false; // B sostenido: al gafete
  }
  switch (static_cast<Id>(event.source)) {
  case Id::Right:
  case Id::Down:
    selected = chosen ? (selected + 1) % COUNT : selected;
    break;
  case Id::Left:
  case Id::Up:
    selected = chosen ? (selected + COUNT - 1) % COUNT : selected;
    break;
  case Id::A:
    led_fx::play(led_fx::Effect::Wave);
    touched = true;
    keep = led_fx::Effect::Wave;
    app_manager::invalidate();
    return true;
  case Id::B:
    led_fx::stop();
    touched = true;
    keep = led_fx::Effect::None;
    app_manager::invalidate();
    return true;
  default:
    return false;
  }
  chosen = true; // El primer toque enciende mi villa
  keep = led_fx::Effect::Fill;
  led_fx::fill(COLORS[selected]);
  app_manager::invalidate();
  return true;
}

// Porra a la SHAKE_HITS-ésima lectura sobre SHAKE_MG, cada una a no más de
// SHAKE_GAP_MS de la anterior (un pico solo, como levantar el badge, no
// cuenta); la siguiente, tras SHAKE_GAP_MS sin lecturas sobre el umbral.
// El gol del Debut (primer botón) o la porra tapan la villa o la ola; al
// terminar, vuelven.
void tick() {
  if (keep != led_fx::Effect::None &&
      led_fx::current() == led_fx::Effect::None) {
    if (keep == led_fx::Effect::Fill) {
      led_fx::fill(COLORS[selected]);
    } else {
      led_fx::play(keep);
    }
  }
  const uint32_t now = millis();
  if (now - polledAt < cfg::lights::SHAKE_POLL_MS) {
    return;
  }
  polledAt = now;
  accelerometer::Sample s = {};
  if (!accelerometer::read(s)) {
    return; // Sin sensor (DevKit sin `acc sim`)
  }
  // Cada cuadrado cabe en int32; la suma de los tres, en uint32.
  const uint32_t g2 = static_cast<uint32_t>(s.xMg * s.xMg) +
                      static_cast<uint32_t>(s.yMg * s.yMg) +
                      static_cast<uint32_t>(s.zMg * s.zMg);
  const bool over =
      g2 > static_cast<uint32_t>(cfg::lights::SHAKE_MG * cfg::lights::SHAKE_MG);
  if (!over) {
    return;
  }
  if (now - lastHitAt > cfg::lights::SHAKE_GAP_MS) {
    hits = 0;
  }
  lastHitAt = now;
  if (hits < cfg::lights::SHAKE_HITS && ++hits == cfg::lights::SHAKE_HITS) {
    led_fx::play(led_fx::Effect::Goal);
  }
}

} // namespace

const app_manager::App APP = {"luces", false, onEnter, onExit,
                              onEvent, draw,  tick};

} // namespace lights
