/**
 * @file futbolito.cpp
 * @brief Pantallas, inclinación, golpes y LEDs del futbolito de mesa.
 *
 * La cancha llena el cuerpo: 5 columnas de 40 px × 7 filas de 24 px. Arriba
 * la portería de la CPU; tus muñecos en negro, los de la CPU en blanco. Una
 * flecha del balón a la celda a la que va (con el rebote en la banda) y un
 * recuadro cuando está frenado: es el momento de patear.
 */
#include "futbolito.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../games/futbolito.h"
#include "../peripherals/buttons.h"
#include "../sensors/accelerometer.h"
#include "../services/power.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"

namespace futbolito_app {
namespace {

constexpr const char *TAG = "futbolito";
namespace fc = cfg::futbolito;
using namespace futbolito;
using app_manager::Area;
using buttons::Id;
using gfx::Color;

constexpr int16_t COL_W = 40;
constexpr int16_t ROW_H = 24;
static_assert(COL_W * COLUMNS <= 200, "la cancha no cabe a lo ancho");

enum class Phase : uint8_t { Place, Play, Final };

game::State<Phase> phase;
Match match;
Step last = {};
uint32_t nextSeed = 0;
uint32_t seed = 0;
uint32_t startMs = 0;
uint32_t durationS = 0; // Del último partido terminado
uint32_t steppedAt = 0;
uint32_t polledAt = 0;
uint32_t tapAt = 0;
uint16_t kicks = 0;    // Golpes y A durante el partido
bool started = false;  // Hay partido (en Place = pausa)
bool tiltMode = false; // false = con botones
bool sensor = false;   // read() responde (LIS2DH o `acc sim`)
bool kickLatch = false;
int8_t shift = 0;
// Plano: desde cuándo, y la suma de la inclinación para el cero.
bool flatRun = false;
uint32_t flatSince = 0;
int32_t flatSum = 0;
uint16_t flatSamples = 0;
int16_t zero = 0;
uint32_t liftedSince = 0; // 0 = plano

int16_t tiltAxis(const accelerometer::Sample &s) {
  return fc::TILT_AXIS == 0 ? s.xMg : s.yMg;
}

void enter(Phase next, bool full = false) {
  phase.set(next, millis());
  app_manager::invalidate(full);
}

// Las barras en los LEDs, salvo mientras suena un gol o un error.
void showRods(bool kick = false) {
  const led_fx::Effect fx = led_fx::current();
  if (fx == led_fx::Effect::None || fx == led_fx::Effect::Rods) {
    led_fx::rods(shift + MAX_SHIFT, kick);
  }
}

void stopRods() {
  if (led_fx::current() == led_fx::Effect::Rods) {
    led_fx::stop();
  }
}

void setShift(int8_t value) {
  if (value != shift) {
    shift = value;
    LOG_I(TAG, "barras %d", shift);
  }
  showRods();
}

void play(bool tilt) {
  const uint32_t now = millis();
  tiltMode = tilt;
  if (!started) {
    seed = nextSeed != 0 ? nextSeed : esp_random();
    nextSeed = 0;
    match.start(seed);
    last = {};
    started = true;
    startMs = now;
    kicks = 0;
    LOG_I(TAG, "partido semilla=%lu modo=%s", static_cast<unsigned long>(seed),
          tilt ? "mesa" : "botones");
  } else {
    LOG_I(TAG, "sigue modo=%s cero=%d", tilt ? "mesa" : "botones", zero);
  }
  shift = 0;
  kickLatch = false;
  liftedSince = 0;
  steppedAt = now;
  power::holdAwake(power::Hold::Game);
  showRods();
  enter(Phase::Play, true); // Saque con refresco completo
}

void pause() {
  LOG_I(TAG, "pausa %u-%u", match.goals[PLAYER], match.goals[CPU]);
  power::release(power::Hold::Game);
  stopRods();
  flatRun = false;
  enter(Phase::Place);
}

void finish() {
  const int w = match.winner();
  durationS = (millis() - startMs) / 1000;
  LOG_I(TAG, "fin %s %u-%u dur=%lus ticks=%u golpes=%u semilla=%lu",
        w == 0   ? "ganado"
        : w == 1 ? "perdido"
                 : "empate",
        match.goals[PLAYER], match.goals[CPU],
        static_cast<unsigned long>(durationS), match.ticks, kicks,
        static_cast<unsigned long>(seed));
  started = false;
  power::release(power::Hold::Game);
  led_fx::play(w == 1 ? led_fx::Effect::Error : led_fx::Effect::Goal);
  enter(Phase::Final, true);
}

void kick(uint32_t now) {
  if (!phase.is(Phase::Play)) {
    return;
  }
  ++kicks;
  kickLatch = true;
  tapAt = now; // Golpear (o presionar A) sobre la mesa lo ladea
  showRods(true);
}

void step(uint32_t now) {
  const Input in = {shift, kickLatch};
  kickLatch = false;
  steppedAt = now;
  last = match.step(in);
  const Ball &b = match.ball;
  LOG_I(TAG, "t=%u in=%d,%u ev=%u lado=%u balon=%d,%d,%d,%d cpu=%d",
        match.ticks, in.shift, in.kick, last.events, last.side, b.row, b.col,
        b.dir, b.drift, match.shift[CPU]);
  if (last.events & GOAL) {
    LOG_I(TAG, "gol %s %u-%u", last.side == PLAYER ? "tu" : "cpu",
          match.goals[PLAYER], match.goals[CPU]);
    led_fx::play(last.side == PLAYER ? led_fx::Effect::Goal
                                     : led_fx::Effect::Error);
  }
  if (match.over()) {
    finish();
    return;
  }
  app_manager::invalidate((last.events & GOAL) != 0);
}

// Plano sostenido FLAT_MS: el cero es el promedio de la inclinación.
void place(uint32_t now, bool flat, const accelerometer::Sample &s) {
  if (!flat) {
    if (flatRun) {
      flatRun = false;
      app_manager::invalidate();
    }
    return;
  }
  if (!flatRun) {
    flatRun = true;
    flatSince = now;
    flatSum = 0;
    flatSamples = 0;
    app_manager::invalidate();
  }
  flatSum += tiltAxis(s);
  ++flatSamples;
  if (now - flatSince >= fc::FLAT_MS) {
    zero = flatSum / flatSamples;
    flatRun = false;
    play(true);
  }
}

void poll(uint32_t now) {
  if (accelerometer::readClick()) {
    kick(now);
  }
  accelerometer::Sample s = {};
  const bool had = sensor;
  sensor = accelerometer::read(s);
  if (sensor != had && phase.is(Phase::Place)) {
    app_manager::invalidate();
  }
  if (!sensor) {
    return;
  }
  const bool flat = abs(s.zMg) >= fc::FLAT_MG;
  if (phase.is(Phase::Place)) {
    place(now, flat, s);
    return;
  }
  if (!phase.is(Phase::Play) || !tiltMode || now - tapAt < fc::TAP_BLANK_MS) {
    return;
  }
  if (!flat) {
    liftedSince = liftedSince != 0 ? liftedSince : now;
    if (now - liftedSince >= fc::LIFT_MS) {
      pause();
    }
    return;
  }
  liftedSince = 0;
  const int tilt = (tiltAxis(s) - zero) * fc::TILT_SIGN;
  setShift(tiltShift(tilt, shift, fc::TILT_DEADBAND_MG, fc::TILT_STEP_MG,
                     fc::TILT_HYST_MG));
}

void onEnter() {
  started = false;
  flatRun = false;
  tapAt = millis() - fc::TAP_BLANK_MS;
  accelerometer::setGameMode(true);
  accelerometer::Sample s;
  sensor = accelerometer::read(s);
  enter(Phase::Place);
}

void onExit() {
  if (started) {
    LOG_I(TAG, "abandonado %u-%u ticks=%u", match.goals[PLAYER],
          match.goals[CPU], match.ticks);
    started = false;
  }
  accelerometer::setGameMode(false);
  power::release(power::Hold::Game);
  stopRods();
}

bool onEvent(const ::Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
  switch (phase.get()) {
  case Phase::Place:
    if (id == Id::A) {
      play(false);
      return true;
    }
    return false;
  case Phase::Play:
    if (id == Id::A) {
      kick(millis());
      return true;
    }
    if ((id == Id::Left || id == Id::Right) && !tiltMode) {
      setShift(
          constrain(shift + (id == Id::Left ? -1 : 1), -MAX_SHIFT, MAX_SHIFT));
      return true;
    }
    return id != Id::B;
  case Phase::Final:
    if (id == Id::A) {
      enter(Phase::Place);
      return true;
    }
    return false;
  }
  return false;
}

void tick() {
  const uint32_t now = millis();
  if (now - polledAt >= fc::POLL_MS) {
    polledAt = now;
    poll(now);
  }
  if (!phase.is(Phase::Play)) {
    return;
  }
  app_manager::holdOpen(); // Inclinar y golpear no son botones
  if (app_manager::idle() && now - steppedAt >= fc::TICK_MS) {
    step(now);
  }
}

// --- Dibujo ------------------------------------------------------------------
Area scoreTitle(gfx::Framebuffer &fb, const Area &area) {
  char title[24];
  snprintf(title, sizeof(title), "Tú %u - %u CPU", match.goals[PLAYER],
           match.goals[CPU]);
  return theme::drawTitle(fb, area, title);
}

void drawPlace(gfx::Framebuffer &fb, const Area &area) {
  Area body =
      started ? scoreTitle(fb, area) : theme::drawTitle(fb, area, "Futbolito");
  body = theme::drawSoftkeys(fb, body, "Botones", "Salir");
  const int16_t row = theme::FONT.lineHeight;
  const gfx::Font &big = gfx::FONT_10X20B;
  int16_t y = body.y + 6;
  if (started) {
    theme::drawCentered(fb, body, y, "Pausa");
    y += row + 4;
  }
  if (sensor) {
    theme::drawCentered(fb, body, y, "Pon el badge", Color::Black, big);
    theme::drawCentered(fb, body, y + big.lineHeight, "sobre la mesa",
                        Color::Black, big);
    y += 2 * big.lineHeight + 6;
    theme::drawCentered(
        fb, body, y, flatRun ? "¡Quieto! Ya casi..." : "Pantalla hacia arriba");
  } else {
    theme::drawCentered(fb, body, y, "Sin acelerómetro", Color::Black, big);
    y += big.lineHeight + 6;
    theme::drawCentered(fb, body, y, "Juega con los botones");
  }
  const char *const help[] = {"Inclina: mueve tus barras",
                              "Golpea la mesa: patea",
                              "Botones: Izq/Der y A patea"};
  y = body.y + body.h - 3 * row - 2;
  for (const char *line : help) {
    theme::drawCentered(fb, body, y, line);
    y += row;
  }
}

int16_t cellX(const Area &field, int8_t col) {
  return field.x + col * COL_W + COL_W / 2;
}

int16_t cellY(const Area &field, int8_t row) {
  return field.y + row * ROW_H + ROW_H / 2;
}

// Red de una portería: un punto cada 4 px, poca tinta para el parcial.
void drawGoal(gfx::Framebuffer &fb, const Area &field, int8_t row) {
  const int16_t top = field.y + row * ROW_H;
  for (int16_t j = top + 2; j < top + ROW_H; j += 4) {
    for (int16_t i = field.x + 2; i < field.x + field.w; i += 4) {
      fb.setPixel(i, j, Color::Black);
    }
  }
  fb.drawHLine(field.x, row == 0 ? top + ROW_H - 1 : top, field.w,
               Color::Black);
}

// Letrero sobre el medio campo (gol, reto logrado o fallido).
void banner(gfx::Framebuffer &fb, const Area &field, const char *text,
            const gfx::Font &font) {
  const int16_t w = gfx::Framebuffer::textWidth(text, font) + 16;
  const int16_t h = font.lineHeight + 8;
  const int16_t x = field.x + (field.w - w) / 2;
  const int16_t y = cellY(field, CENTER_ROW) - h / 2;
  fb.fillRect(x, y, w, h, Color::White);
  fb.drawRect(x, y, w, h, Color::Black);
  theme::drawCentered(fb, field, y + 4, text, Color::Black, font);
}

Area drawField(gfx::Framebuffer &fb, const Area &body, const Match &m) {
  const Area field = {
      static_cast<int16_t>(body.x + (body.w - COLUMNS * COL_W) / 2),
      static_cast<int16_t>(body.y + (body.h - ROWS * ROW_H) / 2),
      COLUMNS * COL_W, ROWS * ROW_H};
  drawGoal(fb, field, 0);
  drawGoal(fb, field, ROWS - 1);
  // Medio campo punteado.
  for (int16_t i = field.x; i < field.x + field.w; i += 4) {
    fb.drawHLine(i, cellY(field, CENTER_ROW), 2, Color::Black);
  }
  for (const Rod &rod : ROD) {
    const int16_t y = cellY(field, rod.row);
    fb.drawHLine(field.x, y, field.w, Color::Black);
    for (uint8_t i = 0; i < rod.dolls; ++i) {
      const int8_t col = dollColumn(rod, m.shift[rod.side], i);
      if (col >= 0 && col < COLUMNS) {
        theme::drawSprite(fb, cellX(field, col), y,
                          rod.side == PLAYER ? theme::SPRITE_DOLL
                                             : theme::SPRITE_DOLL_CPU);
      }
    }
  }

  const Ball &b = m.ball;
  const int16_t bx = cellX(field, b.col);
  const int16_t by = cellY(field, b.row);
  const bool scored = b.row == 0 || b.row == ROWS - 1;
  if (b.dir != 0 && !scored) {
    // Flecha a la celda siguiente (ya con el rebote en la banda).
    Ball next = b;
    roll(next);
    const int16_t tx = bx + (cellX(field, next.col) - bx) * 3 / 4;
    const int16_t ty = by + (cellY(field, next.row) - by) * 3 / 4;
    fb.drawLine(bx, by, tx, ty, Color::Black);
    fb.fillRect(tx - 1, ty - 1, 3, 3, Color::Black);
  } else if (b.dir == 0) {
    fb.drawRect(bx - COL_W / 2 + 2, by - ROW_H / 2 + 1, COL_W - 4, ROW_H - 2,
                Color::Invert); // Frenado: ¡patea!
  }
  theme::drawSprite(fb, bx, by, theme::SPRITE_BALL_FAR);
  return field;
}

void drawPlay(gfx::Framebuffer &fb, const Area &area) {
  Area body = scoreTitle(fb, area);
  body = theme::drawSoftkeys(fb, body, "Patear", "Salir");
  const Area field = drawField(fb, body, match);
  if (last.events & GOAL) {
    banner(fb, field, last.side == PLAYER ? "¡GOL!" : "Gol de la CPU",
           gfx::FONT_12X24B);
  }
}

void drawFinal(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Final");
  body = theme::drawSoftkeys(fb, body, "Otra", "Salir");
  const gfx::Font &big = gfx::FONT_12X24B;
  const int16_t row = theme::FONT.lineHeight;
  const int w = match.winner();
  char text[32];
  int16_t y = body.y + 16;
  theme::drawCentered(fb, body, y,
                      w == 0   ? "¡GANASTE!"
                      : w == 1 ? "PERDISTE"
                               : "EMPATE",
                      Color::Black, big);
  y += big.lineHeight + 4;
  snprintf(text, sizeof(text), "%u - %u", match.goals[PLAYER],
           match.goals[CPU]);
  theme::drawCentered(fb, body, y, text, Color::Black, big);
  y += big.lineHeight + 12;
  snprintf(text, sizeof(text), "Duración %lu:%02lu",
           static_cast<unsigned long>(durationS / 60),
           static_cast<unsigned long>(durationS % 60));
  theme::drawCentered(fb, body, y, text);
  snprintf(text, sizeof(text), "Golpes %u", kicks);
  theme::drawCentered(fb, body, y + row, text);
  if (match.ticks >= MAX_TICKS) {
    theme::drawCentered(fb, body, y + 2 * row, "Se acabó el tiempo");
  }
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  switch (phase.get()) {
  case Phase::Place:
    drawPlace(fb, area);
    break;
  case Phase::Play:
    drawPlay(fb, area);
    break;
  case Phase::Final:
    drawFinal(fb, area);
    break;
  }
}

} // namespace

void setSeed(uint32_t value) { nextSeed = value; }

const app_manager::App APP = {"futbolito", false, onEnter, onExit,
                              onEvent,     draw,  tick};

} // namespace futbolito_app
