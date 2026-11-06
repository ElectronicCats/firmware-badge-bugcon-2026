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
#include "../services/storage.h"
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

// Tutorial: sale solo mientras no exista este archivo (se crea al terminarlo
// o saltarlo) y se repite con Arriba en la pantalla de la mesa. Los retos usan
// la cancha de verdad con la CPU quieta: atrapar el balón, cruzar el tiro y
// atajar.
constexpr const char *FILE_NAME = "futbolito.bin";
constexpr uint16_t FILE_VERSION = 1;
constexpr uint8_t SEEN = 1;
constexpr uint8_t CATCHES = 3; // Balones que atrapar en el primer reto

enum class Kind : uint8_t { Text, Catch, Shoot, Save };
struct Lesson {
  Kind kind;
  const char *title;
  const char *text; // Renglones de 32 caracteres; en un reto, pista al fallar
  const char *win;  // Reto: letrero al lograrlo y al fallar
  const char *lose;
};
const Lesson LESSONS[] = {
    {Kind::Text, "¡Futbolito!",
     "Tus muñecos negros contra los\nblancos de la CPU. Gana quien\nmeta 3 "
     "goles, o el que lleve\nmás al acabarse el tiempo.\n\nAprende en tres "
     "retos o salta\ncon B cuando quieras.",
     nullptr, nullptr},
    {Kind::Text, "Tus barras",
     "Defiendes abajo y atacas hacia\narriba. Tienes 2 barras: 3\ndelanteros "
     "y tu portero.\n¡Se mueven juntas!\n\nIzq/Der las mueven. En la mesa,\n"
     "inclina el badge. Los LEDs\nte dicen dónde están.\n\nReto: pon un "
     "muñeco sobre el\nbalón. ¡Tres veces!",
     nullptr, nullptr},
    {Kind::Catch, "Atrapa el balón", nullptr, "¡Crack!", nullptr},
    {Kind::Text, "Patea y apunta",
     "A patea; en la mesa, un golpe\njunto al badge. Solo patea el\nmuñeco "
     "que toca el balón.\n\nEl tiro sale hacia el lado al\nque tienes tus "
     "barras: a la\nizquierda, al frente o a la\nderecha.\n\nReto: el portero "
     "tapa el\ncentro. ¡Gánale!",
     nullptr, nullptr},
    {Kind::Shoot, "Vence al portero", "Tip: barras a un lado y patea", "¡GOL!",
     "¡La atajó!"},
    {Kind::Text, "Defiende",
     "La flecha marca a dónde va el\nbalón (rebota en las bandas).\nPon un "
     "muñeco en su camino y\nlo frenas: el recuadro dice\n¡patea ya! Si nadie "
     "patea,\nsale débil y derecho.\n\nReto: la CPU tira. ¡Atájalo\ncon tu "
     "portero!",
     nullptr, nullptr},
    {Kind::Save, "Ataja el tiro", "Tip: sigue la flecha", "¡Atajada!",
     "¡Se te fue!"},
    {Kind::Text, "¡A la cancha!",
     "Pon el badge en la mesa con la\npantalla arriba, quieto un\nsegundo: "
     "empieza el partido.\n\nInclínalo para mover tus barras\ny golpea la "
     "mesa para patear.\nLevántalo para pausar.\n\nSin mesa: A juega con "
     "botones.\n¿Repasar? Arriba en la\npantalla de la mesa.",
     nullptr, nullptr},
};
constexpr uint8_t LESSON_COUNT = sizeof(LESSONS) / sizeof(LESSONS[0]);

enum class Phase : uint8_t { Tutorial, Place, Play, Final };
enum class Verdict : uint8_t { None, Wrong, Right };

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
bool drillTilt = false;   // Reto en la mesa: la inclinación mueve las barras
// Tutorial: la cancha de los retos (solo balón y barras) y cómo va.
Match practice;
uint8_t lesson = 0;
uint8_t caught = 0;
Verdict verdict = Verdict::None;
const char *note = nullptr; // Letrero chico del reto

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

// --- Tutorial ----------------------------------------------------------------
Kind kindNow() { return LESSONS[lesson].kind; }

// Una columna que tus delanteros no tapan con las barras donde están.
int8_t looseColumn() {
  int8_t loose[COLUMNS];
  uint8_t n = 0;
  for (int8_t c = 0; c < COLUMNS; ++c) {
    if (!covers(ROD[PLAYER_FORWARDS], shift, c)) {
      loose[n++] = c;
    }
  }
  return loose[esp_random() % n]; // 3 muñecos nunca tapan las 5
}

// Cada vuelta (y cada "Otra vez") arranca con las barras al centro.
void setupDrill() {
  verdict = Verdict::None;
  note = nullptr;
  caught = 0;
  shift = 0;
  practice.shift[PLAYER] = practice.shift[CPU] = 0;
  steppedAt = millis();
  switch (kindNow()) {
  case Kind::Catch:
    practice.ball = {ROD[PLAYER_FORWARDS].row, looseColumn(), 0, 0};
    break;
  case Kind::Shoot: // El portero tapa el centro: derecho no entra
    practice.ball = {ROD[PLAYER_FORWARDS].row, CENTER_COLUMN, 0, 0};
    break;
  case Kind::Save: {
    // Desde el centro: a ±1 tras rebotar o a ±2 derecho, nunca al centro
    // (ahí ya está tu portero).
    const int8_t r = static_cast<int8_t>(esp_random() % 3) - 1;
    const int8_t side = esp_random() % 2 != 0 ? 1 : -1;
    practice.ball = {CENTER_ROW, static_cast<int8_t>(CENTER_COLUMN + r), 1,
                     r != 0 ? r : side};
    break;
  }
  case Kind::Text:
    stopRods();
    return;
  }
  const Ball &b = practice.ball;
  LOG_I(TAG, "reto %u balon=%d,%d,%d,%d", lesson + 1, b.row, b.col, b.dir,
        b.drift);
  showRods();
}

void showLesson(uint8_t n) {
  lesson = n;
  setupDrill();
  enter(Phase::Tutorial);
}

void startTutorial() {
  LOG_I(TAG, "tutorial");
  drillTilt = false;
  flatRun = false;
  liftedSince = 0;
  showLesson(0);
}

void endTutorial(bool done) {
  LOG_I(TAG, "tutorial %s en %u de %u", done ? "terminado" : "saltado",
        lesson + 1, LESSON_COUNT);
  if (!storage::exists(FILE_NAME) &&
      !storage::save(FILE_NAME, FILE_VERSION, &SEEN, sizeof(SEEN))) {
    LOG_W(TAG, "no se guardó %s", FILE_NAME);
  }
  shift = 0;
  flatRun = false;
  stopRods();
  enter(Phase::Place);
}

void judge(bool right) {
  verdict = right ? Verdict::Right : Verdict::Wrong;
  led_fx::play(right ? led_fx::Effect::Goal : led_fx::Effect::Error);
  LOG_I(TAG, "reto %u %s", lesson + 1, right ? "bien" : "mal");
}

void moveDrill(int8_t step) {
  setShift(constrain(shift + step, -MAX_SHIFT, MAX_SHIFT));
  practice.shift[PLAYER] = shift;
  note = nullptr;
  if (kindNow() == Kind::Catch &&
      covers(ROD[PLAYER_FORWARDS], shift, practice.ball.col)) {
    if (++caught == CATCHES) {
      judge(true);
    } else {
      showRods(true); // Destello blanco y el balón salta a otro lado
      practice.ball.col = looseColumn();
    }
  }
  app_manager::invalidate();
}

// A o un golpe: solo patea el muñeco que toca el balón frenado.
void kickDrill() {
  Ball &b = practice.ball;
  if (kindNow() != Kind::Shoot || verdict != Verdict::None || b.dir != 0) {
    return;
  }
  if (covers(ROD[PLAYER_FORWARDS], shift, b.col)) {
    b.dir = forward(PLAYER);
    b.drift = sign(shift);
    note = nullptr;
    steppedAt = millis();
    showRods(true);
  } else {
    note = "Ningún muñeco toca el balón";
  }
  app_manager::invalidate();
}

bool rolling() {
  return phase.is(Phase::Tutorial) && kindNow() != Kind::Text &&
         verdict == Verdict::None && practice.ball.dir != 0;
}

// Como Match::step() con la CPU quieta: sus barras ni se mueven ni patean.
void drillStep(uint32_t now) {
  steppedAt = now;
  Ball &b = practice.ball;
  const Rod *rod = rodAt(b.row);
  if (rod != nullptr && b.dir == -forward(rod->side) &&
      covers(*rod, practice.shift[rod->side], b.col)) {
    b.dir = 0;
    judge(rod->side == PLAYER); // Atajada tuya o del portero de la CPU
  } else {
    roll(b);
    if (b.row == 0 || b.row == ROWS - 1) {
      judge(b.row == 0);
    }
  }
  app_manager::invalidate();
}

// B salta. En un reto sin lograr, Izq/Der mueven las barras (en la mesa, la
// inclinación) y A patea o, tras fallar, lo repite; si no, Izq regresa y
// A/Der siguen.
bool onTutorialEvent(Id id) {
  if (id == Id::B) {
    endTutorial(false);
    return true;
  }
  if (kindNow() != Kind::Text && verdict != Verdict::Right) {
    if (verdict == Verdict::Wrong) {
      if (id == Id::A) {
        setupDrill();
        app_manager::invalidate();
      }
    } else if ((id == Id::Left || id == Id::Right) && !drillTilt) {
      moveDrill(id == Id::Left ? -1 : 1);
    } else if (id == Id::A) {
      kickDrill();
    }
    return true;
  }
  if (id == Id::Left) {
    if (lesson > 0) {
      showLesson(lesson - 1);
    }
  } else if (id == Id::A || id == Id::Right) {
    if (lesson + 1 < LESSON_COUNT) {
      showLesson(lesson + 1);
    } else {
      endTutorial(true);
    }
  }
  return true;
}

// --- Partido -----------------------------------------------------------------
void kick(uint32_t now) {
  if (phase.is(Phase::Tutorial)) {
    tapAt = now;
    kickDrill(); // El golpe en la mesa también patea en el reto
    return;
  }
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

// Plano sostenido FLAT_MS: el cero es el promedio de la inclinación. true
// cuando lo acaba de tomar.
bool settle(uint32_t now, bool flat, const accelerometer::Sample &s) {
  if (!flat) {
    flatRun = false;
    return false;
  }
  if (!flatRun) {
    flatRun = true;
    flatSince = now;
    flatSum = 0;
    flatSamples = 0;
  }
  flatSum += tiltAxis(s);
  ++flatSamples;
  if (now - flatSince < fc::FLAT_MS) {
    return false;
  }
  zero = flatSum / flatSamples;
  flatRun = false;
  return true;
}

void place(uint32_t now, bool flat, const accelerometer::Sample &s) {
  const bool was = flatRun;
  if (settle(now, flat, s)) {
    play(true);
  } else if (flatRun != was) {
    app_manager::invalidate(); // "¡Quieto! Ya casi..."
  }
}

// Tutorial en la mesa: plano un segundo y la inclinación mueve las barras
// como en el partido (Izq/Der ya no); levantarlo LIFT_MS regresa a botones.
void tiltDrill(uint32_t now, bool flat, const accelerometer::Sample &s) {
  if (now - tapAt < fc::TAP_BLANK_MS) {
    return;
  }
  if (!drillTilt) {
    drillTilt = settle(now, flat, s);
    if (drillTilt) {
      LOG_I(TAG, "reto en la mesa cero=%d", zero);
    }
    return;
  }
  if (abs(s.zMg) < fc::LIFT_MG) {
    liftedSince = liftedSince != 0 ? liftedSince : now;
    if (now - liftedSince >= fc::LIFT_MS) {
      LOG_I(TAG, "reto con botones");
      drillTilt = false;
      liftedSince = 0;
    }
    return;
  }
  liftedSince = 0;
  if (kindNow() == Kind::Text || verdict != Verdict::None) {
    return;
  }
  const int8_t to =
      tiltShift((tiltAxis(s) - zero) * fc::TILT_SIGN, shift,
                fc::TILT_DEADBAND_MG, fc::TILT_STEP_MG, fc::TILT_HYST_MG);
  if (to != shift) {
    moveDrill(to - shift);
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
  if (phase.is(Phase::Tutorial)) {
    tiltDrill(now, flat, s);
    return;
  }
  if (phase.is(Phase::Place)) {
    place(now, flat, s);
    return;
  }
  if (!phase.is(Phase::Play) || !tiltMode || now - tapAt < fc::TAP_BLANK_MS) {
    return;
  }
  if (abs(s.zMg) < fc::LIFT_MG) {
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
  if (storage::exists(FILE_NAME)) {
    enter(Phase::Place);
  } else {
    startTutorial();
  }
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
  case Phase::Tutorial:
    return onTutorialEvent(id);
  case Phase::Place:
    if (id == Id::A) {
      play(false);
      return true;
    }
    if (id == Id::Up) {
      startTutorial();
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
  if (rolling() && app_manager::idle() && now - steppedAt >= fc::TICK_MS) {
    drillStep(now);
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
  // Salir abandona el partido en pausa; antes de empezar solo es regresar.
  body = theme::drawSoftkeys(fb, body, "Botones", started ? "Salir" : "Atrás");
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
  const char *const help[] = {
      "Inclina: mueve tus barras", "Golpea la mesa: patea",
      "Botones: Izq/Der y A patea", "Arriba: ¿Cómo se juega?"};
  y = body.y + body.h - 4 * row - 2;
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

// En un reto el título dice qué hacer (o la pista tras fallar) y la cancha
// llena el cuerpo; el resultado va en un letrero sobre el medio campo.
void drawTutorial(gfx::Framebuffer &fb, const Area &area) {
  const Lesson &l = LESSONS[lesson];
  const bool drill = l.kind != Kind::Text;
  const bool done = !drill || verdict == Verdict::Right;
  char title[40];
  if (verdict == Verdict::Wrong) {
    strlcpy(title, l.text, sizeof(title));
  } else if (l.kind == Kind::Catch) {
    snprintf(title, sizeof(title), "%u/%u %s %u/%u", lesson + 1, LESSON_COUNT,
             l.title, caught, CATCHES);
  } else {
    snprintf(title, sizeof(title), "%u/%u %s", lesson + 1, LESSON_COUNT,
             l.title);
  }
  Area body = theme::drawTitle(fb, area, title);
  body = theme::drawSoftkeys(fb, body,
                             verdict == Verdict::Wrong ? "Otra vez"
                             : done                    ? "Seguir"
                             : l.kind == Kind::Shoot   ? "Patear"
                                                       : nullptr,
                             "Saltar");
  if (drill) {
    const Area field = drawField(fb, body, practice);
    if (verdict != Verdict::None) {
      banner(fb, field, verdict == Verdict::Right ? l.win : l.lose,
             gfx::FONT_12X24B);
    } else if (note != nullptr) {
      banner(fb, field, note, theme::FONT);
    }
    return;
  }
  int16_t y = body.y + 4;
  if (lesson == 0) {
    // Una barra de muñecos con el balón en medio.
    const int16_t cx = body.x + body.w / 2;
    y += 6;
    fb.drawHLine(cx - 60, y, 120, Color::Black);
    theme::drawSprite(fb, cx - 40, y, theme::SPRITE_DOLL);
    theme::drawSprite(fb, cx, y, theme::SPRITE_BALL_FAR);
    theme::drawSprite(fb, cx + 40, y, theme::SPRITE_DOLL_CPU);
    y += 14;
  }
  fb.drawText(body.x + 4, y, l.text, theme::FONT, Color::Black);
  theme::drawCentered(fb, body, body.y + body.h - theme::FONT.lineHeight,
                      lesson > 0 ? "Izq: atrás · Der: sigue" : "Der: sigue");
}

void drawFinal(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Final");
  body = theme::drawSoftkeys(fb, body, "Otra vez", "Salir");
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
  case Phase::Tutorial:
    drawTutorial(fb, area);
    break;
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

bool resetTutorial() {
  return !storage::exists(FILE_NAME) || storage::remove(FILE_NAME);
}

const app_manager::App APP = {"futbolito", false, onEnter, onExit,
                              onEvent,     draw,  tick};

} // namespace futbolito_app
