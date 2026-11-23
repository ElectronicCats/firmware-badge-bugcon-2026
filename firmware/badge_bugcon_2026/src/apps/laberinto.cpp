/**
 * @file laberinto.cpp
 * @brief Pantallas, inclinación, flechas y LEDs del laberinto.
 *
 * La cuadrícula se centra en el cuerpo con celdas de hasta CELL_MAX px.
 * Pared = negro; hoyo = aro punteado; meta = ajedrez; pelotita = disco
 * negro con brillo. Una flecha de la pelotita a la celda a la que va o una X
 * en la pared si ahí choca. Entre ticks solo cambian esas 2–3 celdas.
 */
#include "laberinto.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../games/engine.h"
#include "../games/maze.h"
#include "../peripherals/buttons.h"
#include "../sensors/accelerometer.h"
#include "../services/power.h"
#include "../services/storage.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"

namespace laberinto_app {
namespace {

constexpr const char *TAG = "laberinto";
namespace mc = cfg::maze;
using namespace maze;
using app_manager::Area;
using buttons::Id;
using gfx::Color;

constexpr int16_t CELL_MAX = 24;
constexpr char DIR_CHAR[] = "-UDLR"; // Por Dir, para el log

// laberinto.bin es Progress tal cual: si cambia, subir FILE_VERSION. Lugar
// para 16 niveles, así agregar niveles no cambia el formato.
constexpr const char *FILE_NAME = "laberinto.bin";
constexpr uint16_t FILE_VERSION = 1;
constexpr uint8_t SLOTS = 16;
struct Progress {
  uint8_t unlocked;     // Niveles abiertos; 0 = solo el primero
  uint8_t stars[SLOTS]; // Las mejores de cada nivel; 0 = sin terminar
};
static_assert(sizeof(Progress) == 17, "formato de laberinto.bin");
static_assert(LEVEL_COUNT <= SLOTS, "más niveles que lugares en Progress");

enum class Phase : uint8_t { Select, Calibrate, Play, Goal };

game::State<Phase> phase;
Progress progress = {};
bool loaded = false;
size_t selected = 0; // En la lista de niveles
size_t top = 0;
Run run;
Step last = {};
uint8_t levelIndex = 0;
uint8_t nextLevel = 0; // setLevel(): 1..LEVEL_COUNT, 0 = el primero
bool started = false;  // Hay nivel en curso (en Calibrate = pausa)
bool tiltMode = false; // false = con las flechas
bool sensor = false;   // read() responde (LIS2DH o `acc sim`)
uint32_t polledAt = 0;
uint32_t steppedAt = 0;
uint32_t levelMs = 0;   // Al empezar el nivel
uint32_t durationS = 0; // Del último nivel terminado
// Dirección de la inclinación ya filtrada, y la que la quiere reemplazar.
Dir dir = NONE;
Dir candidate = NONE;
uint8_t candidatePolls = 0;
Dir pressed = NONE; // Flecha presionada desde el último tick
Dir shown = NONE;   // Dirección de la flecha en pantalla
// Quieto: desde cuándo, la suma de X/Y para el cero y su rango.
bool stillRun = false;
uint32_t stillSince = 0;
int32_t sumX = 0, sumY = 0;
uint16_t samples = 0;
int16_t minX = 0, maxX = 0, minY = 0, maxY = 0;
int16_t zeroX = 0, zeroY = 0;
uint32_t liftedSince = 0; // 0 = de frente

const Level &level() { return LEVELS[levelIndex]; }

uint8_t unlocked() { return constrain(progress.unlocked, 1, LEVEL_COUNT); }

void load() {
  if (loaded) {
    return;
  }
  loaded = true;
  Progress stored;
  uint16_t version = 0;
  if (storage::load(FILE_NAME, version, &stored, sizeof(stored)) ==
          static_cast<int32_t>(sizeof(stored)) &&
      version == FILE_VERSION) {
    progress = stored;
  }
}

// Al llegar a la meta: las estrellas si mejoraron y el nivel siguiente.
void record(uint8_t stars) {
  const uint8_t open = min<uint8_t>(levelIndex + 2, LEVEL_COUNT);
  if (stars <= progress.stars[levelIndex] && open <= unlocked()) {
    return;
  }
  progress.stars[levelIndex] = max(stars, progress.stars[levelIndex]);
  progress.unlocked = max(open, unlocked());
  if (!storage::save(FILE_NAME, FILE_VERSION, &progress, sizeof(progress))) {
    LOG_W(TAG, "no se guardó el progreso");
  }
}

void enter(Phase next, bool full = false) {
  phase.set(next, millis());
  app_manager::invalidate(full);
}

// La dirección en los LEDs, salvo mientras suena la meta o la caída.
void showTilt(bool bump = false) {
  const led_fx::Effect fx = led_fx::current();
  if (fx == led_fx::Effect::None || fx == led_fx::Effect::Tilt) {
    led_fx::tilt(dir, bump);
  }
}

void stopTilt() {
  if (led_fx::current() == led_fx::Effect::Tilt) {
    led_fx::stop();
  }
}

void play(bool tilt) {
  const uint32_t now = millis();
  tiltMode = tilt;
  if (!started) {
    run.begin(level());
    last = {};
    started = true;
    levelMs = now;
    LOG_I(TAG, "nivel %u/%u par=%u modo=%s", levelIndex + 1, LEVEL_COUNT,
          par(level()), tilt ? "inclinar" : "flechas");
  } else {
    LOG_I(TAG, "sigue modo=%s", tilt ? "inclinar" : "flechas");
  }
  dir = candidate = pressed = shown = NONE;
  candidatePolls = 0;
  liftedSince = 0;
  steppedAt = now;
  power::holdAwake(power::Hold::Game);
  showTilt();
  enter(Phase::Play, true);
}

void pause() {
  LOG_I(TAG, "pausa ticks=%u caidas=%u", run.ticks, run.falls);
  power::release(power::Hold::Game);
  stopTilt();
  stillRun = false;
  enter(Phase::Calibrate);
}

void reachGoal() {
  durationS = (millis() - levelMs) / 1000;
  const uint8_t p = par(level());
  const uint8_t n = stars(p, run.ticks, run.falls);
  LOG_I(TAG, "meta nivel=%u ticks=%u par=%u caidas=%u estrellas=%u dur=%lus",
        levelIndex + 1, run.ticks, p, run.falls, n,
        static_cast<unsigned long>(durationS));
  record(n);
  started = false;
  power::release(power::Hold::Game);
  led_fx::play(led_fx::Effect::Goal);
  enter(Phase::Goal, true);
}

void abandon() {
  if (started) {
    LOG_I(TAG, "abandonado nivel=%u ticks=%u caidas=%u", levelIndex + 1,
          run.ticks, run.falls);
    started = false;
  }
  power::release(power::Hold::Game);
  stopTilt();
}

void toSelect() {
  abandon();
  stillRun = false;
  // Desde la meta, el nivel que se acaba de abrir.
  selected = phase.is(Phase::Goal) ? min<size_t>(levelIndex + 1, unlocked() - 1)
                                   : levelIndex;
  enter(Phase::Select, true);
}

// La flecha presionada ahora o, si ya se soltó, la que se presionó desde el
// último tick (un toque corto también mueve).
Dir arrowDir() {
  const Id ids[] = {Id::Up, Id::Down, Id::Left, Id::Right};
  for (uint8_t i = 0; i < 4; ++i) {
    if (app_manager::isHeld(ids[i])) {
      return static_cast<Dir>(UP + i);
    }
  }
  return pressed;
}

void step(uint32_t now) {
  Dir in = arrowDir();
  if (in == NONE && tiltMode) {
    in = dir;
  }
  pressed = NONE;
  steppedAt = now;
  last = run.step(in);
  if (in != NONE) {
    LOG_I(TAG, "t=%u dir=%c ev=%u bola=%d,%d", run.ticks, DIR_CHAR[in],
          last.events, run.ball.x, run.ball.y);
  }
  if (last.events & GOAL) {
    reachGoal();
    return;
  }
  if (last.events & FALL) {
    LOG_I(TAG, "hoyo caidas=%u", run.falls);
    led_fx::play(led_fx::Effect::Error);
  } else if (last.events & BUMP) {
    showTilt(true);
  }
  // Sin cambios (quieto, o chocando con la misma X) no se gasta un parcial.
  if ((last.events & (MOVE | FALL)) != 0 || in != shown) {
    shown = (last.events & FALL) ? NONE : in;
    app_manager::invalidate((last.events & FALL) != 0);
  }
}

// Quieto SETTLE_MS de frente: el cero es el promedio de X/Y. true cuando lo
// acaba de tomar.
bool settle(uint32_t now, const accelerometer::Sample &s) {
  if (abs(s.zMg) < mc::SETTLE_Z_MG) {
    stillRun = false;
    return false;
  }
  if (stillRun &&
      (max<int16_t>(maxX, s.xMg) - min<int16_t>(minX, s.xMg) > mc::STILL_MG ||
       max<int16_t>(maxY, s.yMg) - min<int16_t>(minY, s.yMg) > mc::STILL_MG)) {
    stillRun = false; // Se movió: vuelve a contar
  }
  if (!stillRun) {
    stillRun = true;
    stillSince = now;
    sumX = sumY = 0;
    samples = 0;
    minX = maxX = s.xMg;
    minY = maxY = s.yMg;
  }
  sumX += s.xMg;
  sumY += s.yMg;
  ++samples;
  minX = min<int16_t>(minX, s.xMg);
  maxX = max<int16_t>(maxX, s.xMg);
  minY = min<int16_t>(minY, s.yMg);
  maxY = max<int16_t>(maxY, s.yMg);
  if (now - stillSince < mc::SETTLE_MS) {
    return false;
  }
  zeroX = sumX / samples;
  zeroY = sumY / samples;
  stillRun = false;
  LOG_I(TAG, "cero x=%d y=%d z=%d", zeroX, zeroY, s.zMg);
  return true;
}

// Inclinación → dirección; una nueva cuenta tras STABLE_POLLS lecturas
// iguales (los picos sueltos del sensor no mueven la pelotita).
void track(const accelerometer::Sample &s) {
  const int dx = (s.yMg - zeroY) * mc::RIGHT_SIGN;
  const int dy = (s.xMg - zeroX) * mc::DOWN_SIGN;
  const Dir want = tiltDir(dx, dy, dir, mc::TILT_DEADBAND_MG, mc::TILT_HYST_MG,
                           mc::AXIS_MARGIN_MG);
  if (want == dir) {
    candidatePolls = 0;
  } else if (want == candidate && ++candidatePolls >= mc::STABLE_POLLS) {
    dir = want;
    candidatePolls = 0;
    LOG_I(TAG, "dir %c dx=%d dy=%d", DIR_CHAR[dir], dx, dy);
  } else if (want != candidate) {
    candidate = want;
    candidatePolls = 1;
  }
  showTilt();
}

void poll(uint32_t now) {
  accelerometer::Sample s = {};
  const bool had = sensor;
  sensor = accelerometer::read(s);
  if (sensor != had && phase.is(Phase::Calibrate)) {
    app_manager::invalidate();
  }
  if (!sensor) {
    return;
  }
  if (phase.is(Phase::Calibrate)) {
    // Al empezar un nivel, tiempo para leer antes de tomar el cero.
    if (!started && phase.elapsed(now) < mc::READ_MS) {
      return;
    }
    const bool was = stillRun;
    if (settle(now, s)) {
      play(true);
    } else if (stillRun != was) {
      app_manager::invalidate(); // "¡Quieto! Ya casi..."
    }
    return;
  }
  if (!phase.is(Phase::Play) || !tiltMode) {
    return;
  }
  if (abs(s.zMg) < mc::LIFT_MG) {
    liftedSince = liftedSince != 0 ? liftedSince : now;
    if (now - liftedSince >= mc::LIFT_MS) {
      pause();
    }
    return;
  }
  liftedSince = 0;
  track(s);
}

void onEnter() {
  load();
  started = false;
  stillRun = false;
  accelerometer::setGameMode(true);
  accelerometer::Sample s;
  sensor = accelerometer::read(s);
  // setLevel() (la consola) va directo a ese nivel, aunque esté cerrado.
  if (nextLevel > 0 && nextLevel <= LEVEL_COUNT) {
    levelIndex = nextLevel - 1;
    enter(Phase::Calibrate);
  } else {
    levelIndex = unlocked() - 1;
    selected = levelIndex;
    enter(Phase::Select);
  }
  nextLevel = 0;
}

void onExit() {
  abandon();
  accelerometer::setGameMode(false);
}

bool onEvent(const ::Event &event) {
  if (phase.is(Phase::Select) &&
      theme::listEvent(event, unlocked(), selected)) {
    return true;
  }
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
  if (id == Id::B && !phase.is(Phase::Select) &&
      !(phase.is(Phase::Goal) && levelIndex + 1 >= LEVEL_COUNT)) {
    toSelect();
    return true;
  }
  switch (phase.get()) {
  case Phase::Select:
    if (id == Id::A) {
      levelIndex = selected;
      enter(Phase::Calibrate, true);
      return true;
    }
    return false;
  case Phase::Calibrate:
    if (id == Id::A) {
      play(false);
      return true;
    }
    return false;
  case Phase::Play:
    switch (id) {
    case Id::Up:
      pressed = UP;
      return true;
    case Id::Down:
      pressed = DOWN;
      return true;
    case Id::Left:
      pressed = LEFT;
      return true;
    case Id::Right:
      pressed = RIGHT;
      return true;
    case Id::A:
      pause();
      return true;
    default:
      return true;
    }
  case Phase::Goal:
    if (id == Id::A) {
      if (levelIndex + 1 >= LEVEL_COUNT) {
        toSelect();
      } else {
        ++levelIndex;
        play(tiltMode); // Mismo cero: sigue en la misma postura
      }
      return true;
    }
    return false;
  }
  return false;
}

void tick() {
  const uint32_t now = millis();
  if (now - polledAt >= mc::POLL_MS) {
    polledAt = now;
    poll(now);
  }
  if (!phase.is(Phase::Play)) {
    return;
  }
  // Inclinar no es un botón. Derecho y sin botones, IDLE_ROOT_MS cierra el
  // juego (si no, olvidado en la mesa no dormiría nunca).
  if (dir != NONE) {
    app_manager::holdOpen();
  }
  if (app_manager::idle() && now - steppedAt >= mc::TICK_MS) {
    step(now);
  }
}

// --- Dibujo ------------------------------------------------------------------
void disc(gfx::Framebuffer &fb, int16_t cx, int16_t cy, int16_t r, Color c) {
  for (int16_t y = -r; y <= r; ++y) {
    int16_t x = 0;
    while ((x + 1) * (x + 1) + y * y <= r * r + r) { // Sin picos
      ++x;
    }
    fb.drawHLine(cx - x, cy + y, 2 * x + 1, c);
  }
}

// Aro de 1 px con el centro punteado (poca tinta).
void hole(gfx::Framebuffer &fb, int16_t cx, int16_t cy, int16_t r) {
  for (int16_t y = -r; y <= r; ++y) {
    for (int16_t x = -r; x <= r; ++x) {
      const int16_t d = x * x + y * y;
      if ((d <= r * r + r && d > (r - 1) * (r - 1) + r - 1) ||
          (d < (r - 3) * (r - 3) && x % 3 == 0 && y % 3 == 0)) {
        fb.setPixel(cx + x, cy + y, Color::Black);
      }
    }
  }
}

struct Grid {
  int16_t x, y, cell;
  int16_t cx(int8_t col) const { return x + col * cell + cell / 2; }
  int16_t cy(int8_t row) const { return y + row * cell + cell / 2; }
};

Grid drawGrid(gfx::Framebuffer &fb, const Area &body) {
  const Level &l = level();
  const int16_t cell =
      min<int16_t>(CELL_MAX, min<int16_t>(body.w / l.w, body.h / l.h));
  const Grid g = {static_cast<int16_t>(body.x + (body.w - l.w * cell) / 2),
                  static_cast<int16_t>(body.y + (body.h - l.h * cell) / 2),
                  cell};
  for (int8_t row = 0; row < l.h; ++row) {
    for (int8_t col = 0; col < l.w; ++col) {
      const int16_t x = g.x + col * cell, y = g.y + row * cell;
      switch (cellAt(l, {col, row})) {
      case WALL:
        fb.fillRect(x, y, cell, cell, Color::Black);
        break;
      case HOLE:
        hole(fb, g.cx(col), g.cy(row), cell / 2 - 2);
        break;
      case FINISH: { // Ajedrez de 3 × 3
        const int16_t sq = (cell - 4) / 3;
        for (int16_t i = 0; i < 3; ++i) {
          for (int16_t j = 0; j < 3; ++j) {
            if ((i + j) % 2 == 0) {
              fb.fillRect(x + 2 + i * sq, y + 2 + j * sq, sq, sq, Color::Black);
            }
          }
        }
        fb.drawRect(x + 2, y + 2, 3 * sq, 3 * sq, Color::Black);
        break;
      }
      default:
        break;
      }
    }
  }
  return g;
}

void drawBall(gfx::Framebuffer &fb, const Grid &g) {
  const Pos b = run.ball;
  const int16_t bx = g.cx(b.x), by = g.cy(b.y);
  const int16_t r = g.cell / 2 - 3;
  if (shown != NONE) {
    const Pos to = next(b, shown);
    const int16_t tx = g.cx(to.x), ty = g.cy(to.y);
    if (run.cell(to) != WALL) {
      // Flecha a 3/4 de la celda siguiente.
      const int16_t ax = bx + (tx - bx) * 3 / 4, ay = by + (ty - by) * 3 / 4;
      fb.drawLine(bx, by, ax, ay, Color::Black);
      fb.fillRect(ax - 1, ay - 1, 3, 3, Color::Black);
    } else {
      // X blanca en la pared, junto a la pelotita: ahí choca.
      const int16_t xx = bx + (tx - bx) * 3 / 4, xy = by + (ty - by) * 3 / 4;
      fb.drawLine(xx - 3, xy - 3, xx + 3, xy + 3, Color::Invert);
      fb.drawLine(xx - 3, xy + 3, xx + 3, xy - 3, Color::Invert);
    }
  }
  disc(fb, bx, by, r, Color::Black);
  fb.fillRect(bx - r / 2, by - r / 2, 2, 2, Color::White); // Brillo
}

// Letrero sobre el centro del cuerpo.
void banner(gfx::Framebuffer &fb, const Area &body, const char *text) {
  const gfx::Font &font = gfx::FONT_12X24B;
  const int16_t w = gfx::Framebuffer::textWidth(text, font) + 16;
  const int16_t h = font.lineHeight + 8;
  const int16_t x = body.x + (body.w - w) / 2;
  const int16_t y = body.y + (body.h - h) / 2;
  fb.fillRect(x, y, w, h, Color::White);
  fb.drawRect(x, y, w, h, Color::Black);
  theme::drawCentered(fb, body, y + 4, text, Color::Black, font);
}

Area levelTitle(gfx::Framebuffer &fb, const Area &area) {
  char title[32];
  snprintf(title, sizeof(title), "Nivel %u/%u · Caídas %u", levelIndex + 1,
           LEVEL_COUNT, started ? run.falls : 0);
  return theme::drawTitle(fb, area, title);
}

void drawCalibrate(gfx::Framebuffer &fb, const Area &area) {
  Area body =
      started ? levelTitle(fb, area) : theme::drawTitle(fb, area, "Laberinto");
  body = theme::drawSoftkeys(fb, body, "Jugar con flechas", "Niveles");
  const int16_t row = theme::FONT.lineHeight;
  const gfx::Font &big = gfx::FONT_10X20B;
  int16_t y = body.y + 6;
  if (started) {
    theme::drawCentered(fb, body, y, "Pausa");
    y += row + 4;
  }
  if (sensor) {
    theme::drawCentered(fb, body, y, "Sostén el badge", Color::Black, big);
    theme::drawCentered(fb, body, y + big.lineHeight, "quieto", Color::Black,
                        big);
    y += 2 * big.lineHeight + 6;
    theme::drawCentered(fb, body, y,
                        stillRun ? "¡Quieto! Ya casi..."
                                 : "En la mano o en la mesa");
  } else {
    theme::drawCentered(fb, body, y, "Sin acelerómetro", Color::Black, big);
    y += big.lineHeight + 6;
    theme::drawCentered(fb, body, y, "Juega con las flechas");
  }
  const char *const help[] = {
      "Inclina: la pelotita rueda", "Derecho: se detiene",
      "Esquiva hoyos, llega a la meta", "A: pausa · De lado: pausa"};
  y = body.y + body.h - 4 * row - 2;
  for (const char *line : help) {
    theme::drawCentered(fb, body, y, line);
    y += row;
  }
}

void drawPlay(gfx::Framebuffer &fb, const Area &area) {
  Area body = levelTitle(fb, area);
  body = theme::drawSoftkeys(fb, body, "Pausa", "Niveles");
  const Grid g = drawGrid(fb, body);
  drawBall(fb, g);
  if (last.events & FALL) {
    banner(fb, body, "¡Al hoyo!");
  }
}

// Estrella de 16 × 16: rellena si se ganó, si no, solo el contorno.
constexpr uint16_t STAR[16] = {0x0180, 0x0180, 0x03C0, 0x03C0, 0x07E0, 0xFFFF,
                               0x7FFE, 0x3FFC, 0x1FF8, 0x0FF0, 0x1FF8, 0x1E78,
                               0x3C3C, 0x381C, 0x700E, 0x6006};

bool starAt(int16_t x, int16_t y) {
  return x >= 0 && y >= 0 && x < 16 && y < 16 && (STAR[y] >> (15 - x)) & 1;
}

void drawStar(gfx::Framebuffer &fb, int16_t x0, int16_t y0, bool filled) {
  for (int16_t y = 0; y < 16; ++y) {
    for (int16_t x = 0; x < 16; ++x) {
      const bool edge = !starAt(x - 1, y) || !starAt(x + 1, y) ||
                        !starAt(x, y - 1) || !starAt(x, y + 1);
      if (starAt(x, y) && (filled || edge)) {
        fb.setPixel(x0 + x, y0 + y, Color::Black);
      }
    }
  }
}

void drawGoal(gfx::Framebuffer &fb, const Area &area) {
  const bool lastLevel = levelIndex + 1 >= LEVEL_COUNT;
  Area body = theme::drawTitle(fb, area, lastLevel ? "¡Terminaste!" : "¡Meta!");
  body = theme::drawSoftkeys(fb, body, lastLevel ? "Niveles" : "Siguiente",
                             lastLevel ? "Salir" : "Niveles");
  const gfx::Font &big = gfx::FONT_12X24B;
  const int16_t row = theme::FONT.lineHeight;
  const uint8_t p = par(level());
  const uint8_t n = stars(p, run.ticks, run.falls);
  char text[32];
  int16_t y = body.y + 12;
  snprintf(text, sizeof(text), "Nivel %u", levelIndex + 1);
  theme::drawCentered(fb, body, y, text, Color::Black, big);
  y += big.lineHeight + 8;
  const int16_t sx = body.x + (body.w - 3 * 16 - 2 * 8) / 2;
  for (uint8_t i = 0; i < 3; ++i) {
    drawStar(fb, sx + i * 24, y, i < n);
  }
  y += 16 + 12;
  snprintf(text, sizeof(text), "Pasos %u (mínimo %u)", run.ticks, p);
  theme::drawCentered(fb, body, y, text);
  snprintf(text, sizeof(text), "Caídas %u", run.falls);
  theme::drawCentered(fb, body, y + row, text);
  snprintf(text, sizeof(text), "Tiempo %lu:%02lu",
           static_cast<unsigned long>(durationS / 60),
           static_cast<unsigned long>(durationS % 60));
  theme::drawCentered(fb, body, y + 2 * row, text);
}

// "Nivel n" y sus estrellas (* ganada, · no), o "Nuevo" sin terminar.
const char *levelLabel(size_t i, char *right) {
  static char text[12];
  snprintf(text, sizeof(text), "Nivel %u", static_cast<unsigned>(i + 1));
  const uint8_t n = progress.stars[i];
  if (n == 0) {
    strcpy(right, "Nuevo");
  } else {
    for (uint8_t k = 0; k < 3; ++k) {
      strcat(right, k < n ? "*" : "·");
    }
  }
  return text;
}

// La lista arriba; abajo las estrellas ganadas y, si falta, cómo se abre el
// nivel siguiente.
void drawSelect(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Laberinto");
  body = theme::drawSoftkeys(fb, body, "Jugar", "Atrás");
  const int16_t row = theme::FONT.lineHeight;
  const bool more = unlocked() < LEVEL_COUNT;
  const int16_t foot = 16 + 8 + (more ? row + 2 : 0);
  Area list = body;
  list.h -= foot;
  theme::drawList(fb, list, unlocked(), selected, top, levelLabel);
  unsigned total = 0;
  for (uint8_t i = 0; i < LEVEL_COUNT; ++i) {
    total += progress.stars[i];
  }
  char text[12];
  snprintf(text, sizeof(text), "%u/%u", total, 3u * LEVEL_COUNT);
  const gfx::Font &font = gfx::FONT_8X16B;
  const int16_t w = 16 + 6 + gfx::Framebuffer::textWidth(text, font);
  const int16_t x = body.x + (body.w - w) / 2;
  int16_t y = list.y + list.h + 4;
  drawStar(fb, x, y, true);
  fb.drawText(x + 22, y, text, font, Color::Black);
  if (more) {
    theme::drawCentered(fb, body, y + 16 + 4, "Llega a la meta: se abre otro");
  }
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  switch (phase.get()) {
  case Phase::Select:
    drawSelect(fb, area);
    break;
  case Phase::Calibrate:
    drawCalibrate(fb, area);
    break;
  case Phase::Play:
    drawPlay(fb, area);
    break;
  case Phase::Goal:
    drawGoal(fb, area);
    break;
  }
}

} // namespace

void setLevel(uint8_t value) { nextLevel = value; }

bool resetProgress() {
  progress = {};
  loaded = true;
  return !storage::exists(FILE_NAME) || storage::remove(FILE_NAME);
}

const app_manager::App APP = {"laberinto", false, onEnter, onExit,
                              onEvent,     draw,  tick};

} // namespace laberinto_app
