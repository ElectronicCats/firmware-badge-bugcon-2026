/**
 * @file penalty.cpp
 * @brief Pantallas, botones y récords de los penales contra la CPU.
 *
 * Arte: sprites de theme (firmware/art/): portería con red vista
 * desde el tirador, áreas en perspectiva, portero, balón y el marcador de la
 * tanda arriba. Lo que cambia entre cuadros es poco (balón, portero, una
 * línea de texto) para que el refresco parcial no deje fantasmas.
 */
#include "penalty.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../peripherals/buttons.h"
#include "../services/specials.h"
#include "../services/storage.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"

namespace penalty_app {
namespace {

constexpr const char *TAG = "penales";
constexpr const char *FILE_NAME = "games.bin";
constexpr uint16_t FILE_VERSION = 1;
// games.bin es Records tal cual: si cambia, subir FILE_VERSION.
static_assert(sizeof(Records) == 10, "formato de games.bin");
constexpr uint8_t SHOT_FRAMES = 3; // Trayectoria: salida, medio camino, llegada
constexpr uint8_t START_AIM = 4;   // Abajo al centro

using app_manager::Area;
using buttons::Id;
using gfx::Color;
using penalty::Result;

enum class Phase : uint8_t { Intro, Aim, Meter, Dive, Shot, Shown, Final };

game::State<Phase> phase;
game::Frames frames;
game::Timer resultTimer;
penalty::Match match;
penalty::Match board; // Lo que muestra el marcador: sin el tiro en el aire
penalty::Cpu cpu;
Records rec = {};
bool loaded = false;
uint32_t nextSeed = 0;
uint32_t seed = 0;
uint32_t startMs = 0; // Inicio de la tanda: dur= en el log
uint8_t aim = START_AIM;
uint8_t dive = penalty::CENTER; // Portero del tiro actual (jugador o CPU)
penalty::Shot shot = {};
Result result = Result::Goal;
bool playerShot = true; // Quién tiró el tiro que se muestra
bool newRecord = false;

void load() {
  if (loaded) {
    return;
  }
  loaded = true;
  Records stored;
  uint16_t version = 0;
  if (storage::load(FILE_NAME, version, &stored, sizeof(stored)) ==
          static_cast<int32_t>(sizeof(stored)) &&
      version == FILE_VERSION) {
    rec = stored;
  }
}

void enter(Phase next) {
  phase.set(next, millis());
  app_manager::invalidate();
}

void finish() {
  const bool won = match.playerWon();
  ++rec.played;
  rec.won += won;
  rec.streak = won ? min(rec.streak + 1, 255) : 0;
  newRecord = match.saves > rec.bestSaves || rec.streak > rec.bestStreak;
  rec.bestSaves = max(rec.bestSaves, match.saves);
  rec.bestStreak = max(rec.bestStreak, rec.streak);
  memcpy(rec.seen, cpu.seen, sizeof(rec.seen));
  if (!storage::save(FILE_NAME, FILE_VERSION, &rec, sizeof(rec))) {
    LOG_W(TAG, "no se guardó %s", FILE_NAME);
  }
  LOG_I(TAG,
        "fin %s %u-%u atajadas=%u tiros=%u dur=%lus semilla=%lu partidas=%u "
        "ganadas=%u",
        won ? "ganada" : "perdida", match.goals[0], match.goals[1], match.saves,
        match.taken[0] + match.taken[1],
        static_cast<unsigned long>((millis() - startMs) / 1000),
        static_cast<unsigned long>(seed), rec.played, rec.won);
  led_fx::play(won ? led_fx::Effect::Goal : led_fx::Effect::Error);
  enter(Phase::Final);
  // Después de Final: el aviso de la estampa (apps/album) queda encima.
  if (match.saves >= penalty::GOLDEN_GLOVE_SAVES) {
    specials::award(specials::Id::GoldenGlove);
  }
}

void nextKick() {
  if (match.over()) {
    finish();
    return;
  }
  dive = penalty::CENTER;
  enter(match.shooter() == 0 ? Phase::Aim : Phase::Dive);
}

void startMatch() {
  seed = nextSeed != 0 ? nextSeed : esp_random();
  nextSeed = 0;
  startMs = millis();
  match = {};
  board = {};
  memcpy(cpu.seen, rec.seen, sizeof(cpu.seen));
  cpu.start(seed);
  aim = START_AIM;
  LOG_I(TAG, "tanda semilla=%lu", static_cast<unsigned long>(seed));
  nextKick();
}

void kick() {
  playerShot = match.shooter() == 0;
  result = penalty::resolve(shot, dive);
  match.record(result);
  LOG_I(TAG, "tiro %s zona=%u pot=%u portero=%u %s marcador=%u-%u",
        playerShot ? "tu" : "cpu", shot.zone, shot.power, dive,
        result == Result::Goal    ? "gol"
        : result == Result::Saved ? "atajada"
                                  : "afuera",
        match.goals[0], match.goals[1]);
  frames.start(SHOT_FRAMES, millis());
  enter(Phase::Shot);
}

void onEnter() {
  load();
  enter(Phase::Intro);
}

void onExit() {
  if (led_fx::current() == led_fx::Effect::Meter) {
    led_fx::stop();
  }
}

bool onEvent(const Event &event) {
  const bool press = event.type == EventType::ButtonPressed;
  const auto id = static_cast<Id>(event.source);
  switch (phase.get()) {
  case Phase::Intro:
  case Phase::Final:
    if (press && id == Id::A) {
      startMatch();
      return true;
    }
    return false;
  case Phase::Aim:
    if (!press) {
      return false;
    }
    if (id == Id::Left || id == Id::Right) {
      const uint8_t col = penalty::column(aim);
      const uint8_t moved = id == Id::Left ? (col > 0 ? col - 1 : col)
                                           : min(col + 1, penalty::COLUMNS - 1);
      aim = aim - col + moved;
    } else if (id == Id::Up || id == Id::Down) {
      aim = (id == Id::Up ? 0 : penalty::COLUMNS) + penalty::column(aim);
    } else if (id == Id::A) {
      led_fx::meter(0); // El cuadro sale aquí mismo (< 30 ms)
      enter(Phase::Meter);
      return true;
    } else {
      return false;
    }
    app_manager::invalidate();
    return true;
  case Phase::Meter:
    if (id != Id::A) {
      return false; // B sale (onExit apaga el medidor)
    }
    if (event.type == EventType::ButtonReleased) {
      shot = {aim, game::pingPong(phase.elapsed(millis()),
                                  cfg::game::METER_PERIOD_MS)};
      led_fx::stop();
      dive = cpu.dive(); // Antes de ver el tiro
      cpu.learn(penalty::column(aim));
      kick();
    }
    return true;
  case Phase::Dive:
    if (!press) {
      return false;
    }
    if (id == Id::Left || id == Id::Right) {
      dive = id == Id::Left ? (dive > 0 ? dive - 1 : dive)
                            : min(dive + 1, penalty::COLUMNS - 1);
      app_manager::invalidate();
      return true;
    }
    if (id == Id::A) {
      shot = cpu.shoot();
      kick();
      return true;
    }
    return false;
  case Phase::Shown:
    if (press && id == Id::A) { // Seguir sin esperar
      resultTimer.stop();
      nextKick();
      return true;
    }
    return false;
  default:
    return press && id == Id::A; // Durante el tiro A no hace nada
  }
}

void tick() {
  const uint32_t now = millis();
  switch (phase.get()) {
  case Phase::Meter:
    led_fx::meter(
        game::pingPong(phase.elapsed(now), cfg::game::METER_PERIOD_MS));
    break;
  case Phase::Shot:
    if (frames.advance(now, app_manager::idle(), cfg::game::FRAME_MS)) {
      app_manager::invalidate();
    } else if (frames.done()) {
      // Bueno para el jugador: su gol o su atajada.
      const bool good = playerShot == (result == Result::Goal);
      led_fx::play(good ? led_fx::Effect::Goal : led_fx::Effect::Error);
      LOG_I(TAG, "resultado tras %lu ms",
            static_cast<unsigned long>(phase.elapsed(now)));
      resultTimer.start(now, cfg::game::RESULT_MS);
      board = match;
      enter(Phase::Shown);
    }
    break;
  case Phase::Shown:
    if (resultTimer.fired(now)) {
      nextKick();
    }
    break;
  default:
    break;
  }
}

// --- Dibujo ------------------------------------------------------------------
constexpr int16_t NET = 8;  // Paso de la red de la portería
constexpr int16_t MARK = 8; // Marca de un tiro en el marcador
constexpr uint8_t MARKS = penalty::KICKS;

// Marcas de los últimos 5 tiros de un lado (en muerte súbita se recorren):
// cuadro lleno = gol, X = fallado, punto = falta tirar.
void drawMarks(gfx::Framebuffer &fb, int16_t x, int16_t y, const char *label,
               uint8_t side) {
  x = fb.drawText(x, y - 2, label, theme::FONT, Color::Black) + 4;
  const uint8_t taken = board.taken[side];
  const uint8_t first = taken > MARKS ? taken - MARKS : 0;
  for (uint8_t i = 0; i < MARKS; ++i, x += MARK + 3) {
    const uint8_t k = first + i;
    if (k >= taken) {
      fb.fillRect(x + MARK / 2 - 1, y + MARK / 2 - 1, 2, 2, Color::Black);
    } else if (board.history[side] >> (taken - 1 - k) & 1) {
      fb.fillRect(x, y, MARK, MARK, Color::Black);
    } else {
      fb.drawLine(x, y, x + MARK - 1, y + MARK - 1, Color::Black);
      fb.drawLine(x, y + MARK - 1, x + MARK - 1, y, Color::Black);
    }
  }
}

// Portero parado en cx (`jump` px arriba del suelo) o lanzado (acostado) a
// la altura `y` con las manos en cx, donde llega el balón si lo ataja.
void drawKeeper(gfx::Framebuffer &fb, int16_t cx, int16_t ground, int16_t jump,
                bool diving, bool toLeft, int16_t y) {
  if (!diving) {
    const theme::Sprite &s = theme::SPRITE_KEEPER;
    theme::drawSprite(fb, cx, ground - jump - s.h / 2, s);
    return;
  }
  const theme::Sprite &s =
      toLeft ? theme::SPRITE_KEEPER_DIVE_LEFT : theme::SPRITE_KEEPER_DIVE_RIGHT;
  const int16_t reach = s.w / 2 + 3;
  theme::drawSprite(fb, toLeft ? cx + reach : cx - reach, y, s);
}

// Red: retícula punteada (un píxel de cada dos), poca tinta para el parcial.
void drawNet(gfx::Framebuffer &fb, int16_t x, int16_t y, int16_t w, int16_t h) {
  for (int16_t j = y + NET; j < y + h; j += NET) {
    for (int16_t i = x; i < x + w; i += 2) {
      fb.setPixel(i, j, Color::Black);
    }
  }
  for (int16_t i = x + NET; i < x + w; i += NET) {
    for (int16_t j = y; j < y + h; j += 2) {
      fb.setPixel(i, j, Color::Black);
    }
  }
}

void drawPitch(gfx::Framebuffer &fb, const Area &area) {
  const Phase now = phase.get();
  char title[24];
  snprintf(title, sizeof(title), "Tú %u - %u CPU", board.goals[0],
           board.goals[1]);
  Area body = theme::drawTitle(fb, area, title);
  body = theme::drawSoftkeys(fb, body,
                             now == Phase::Aim || now == Phase::Meter
                                 ? "Tirar" // Tira al soltar A
                             : now == Phase::Dive  ? "Lanzarse"
                             : now == Phase::Shown ? "Seguir"
                                                   : nullptr,
                             "Salir"); // B abandona la tanda en cualquier fase

  drawMarks(fb, body.x + 4, body.y + 4, "Tú", 0);
  drawMarks(fb, body.x + body.w / 2 + 4, body.y + 4, "CPU", 1);

  // Portería y zonas.
  const int16_t goalW = body.w - 40;
  const int16_t goalH = 60;
  const int16_t goalX = body.x + 20;
  const int16_t goalY = body.y + 30;
  const int16_t ground = goalY + goalH;
  const int16_t zoneW = goalW / penalty::COLUMNS;
  const int16_t zoneH = goalH / penalty::ROWS;
  drawNet(fb, goalX, goalY, goalW, goalH);
  fb.fillRect(goalX - 3, goalY - 3, goalW + 6, 3, Color::Black); // Travesaño
  fb.fillRect(goalX - 3, goalY, 3, goalH, Color::Black);
  fb.fillRect(goalX + goalW, goalY, 3, goalH, Color::Black);
  fb.drawHLine(body.x, ground, body.w, Color::Black);
  // Cancha en perspectiva: área chica y el frente del área grande.
  const int16_t smallY = ground + 12;
  fb.drawLine(goalX - 6, ground, goalX - 14, smallY, Color::Black);
  fb.drawLine(goalX + goalW + 5, ground, goalX + goalW + 13, smallY,
              Color::Black);
  fb.drawHLine(goalX - 14, smallY, goalW + 28, Color::Black);
  fb.drawHLine(body.x, ground + 50, body.w, Color::Black);

  const auto zoneX = [&](uint8_t col) {
    return static_cast<int16_t>(goalX + col * zoneW + zoneW / 2);
  };
  const auto zoneY = [&](uint8_t r) {
    return static_cast<int16_t>(goalY + r * zoneH + zoneH / 2);
  };
  const bool shooting = now == Phase::Shot || now == Phase::Shown;
  const uint8_t last = SHOT_FRAMES - 1;
  const uint8_t frame = now == Phase::Shown ? last : frames.index();

  // El portero se lanza en el último cuadro a keeperZone() (al centro salta
  // si va arriba). Mientras el jugador elige, una flecha bajo la columna a la
  // que se lanzará.
  if (shooting && frame == last) {
    const uint8_t zone = penalty::keeperZone(shot, dive, result);
    const uint8_t col = penalty::column(zone);
    const uint8_t r = penalty::row(zone);
    drawKeeper(fb, zoneX(col), ground, r == 0 ? zoneH / 2 : 0,
               col != penalty::CENTER, col < penalty::CENTER, zoneY(r));
  } else {
    drawKeeper(fb, zoneX(penalty::CENTER), ground, 0, false, false, 0);
  }
  if (now == Phase::Dive) {
    const int16_t x = zoneX(dive);
    for (int16_t i = 0; i < 6; ++i) {
      fb.drawHLine(x - i, ground + 3 + i, 2 * i + 1, Color::Black);
    }
  }

  // Mira en la zona elegida (invertida: se ve también sobre el portero).
  if (now == Phase::Aim || now == Phase::Meter) {
    const int16_t x = zoneX(penalty::column(aim));
    const int16_t y = zoneY(penalty::row(aim));
    fb.drawRect(x - 8, y - 8, 17, 17, Color::Invert);
    fb.drawHLine(x - 4, y, 4, Color::Invert);
    fb.drawHLine(x + 1, y, 4, Color::Invert);
    fb.drawVLine(x, y - 4, 9, Color::Invert);
  }

  // Balón: del punto de penal a la zona (o por encima del travesaño).
  const int16_t spotX = body.x + body.w / 2;
  const int16_t spotY = ground + 32;
  int16_t ballX = spotX;
  int16_t ballY = spotY;
  if (shooting) {
    const int16_t toX = zoneX(penalty::column(shot.zone));
    const int16_t toY = result == Result::Out
                            ? goalY - 3 - theme::SPRITE_BALL_FAR.h / 2 - 4
                            : zoneY(penalty::row(shot.zone));
    ballX = spotX + (toX - spotX) * frame / last;
    ballY = spotY + (toY - spotY) * frame / last;
  }
  const theme::Sprite &ball =
      shooting && frame > 0 ? theme::SPRITE_BALL_FAR : theme::SPRITE_BALL;
  fb.fillRect(spotX - 4, spotY + theme::SPRITE_BALL.h / 2, 8, 2, Color::Black);
  // Con papel: tapa la red y se ve también encima del portero.
  theme::drawSprite(fb, ballX, ballY, ball);

  // Una línea al pie: qué hacer o el resultado en grande.
  const int16_t bottom = body.y + body.h;
  if (now == Phase::Shown) {
    const char *text = result == Result::Goal    ? "¡GOL!"
                       : result == Result::Saved ? "¡ATAJADA!"
                                                 : "¡AFUERA!";
    theme::drawCentered(fb, body, bottom - gfx::FONT_12X24B.lineHeight, text,
                        Color::Black, gfx::FONT_12X24B);
    return;
  }
  const char *hint = now == Phase::Aim     ? "Apunta y mantén A"
                     : now == Phase::Meter ? "¡Suelta A antes del último LED!"
                     : now == Phase::Dive  ? "Elige lado y presiona A"
                                           : "";
  theme::drawCentered(fb, body, bottom - theme::FONT.lineHeight - 2, hint);
}

void drawLines(gfx::Framebuffer &fb, const Area &body, int16_t y,
               const char *const *lines, uint8_t count) {
  for (uint8_t i = 0; i < count; ++i) {
    theme::drawCentered(fb, body, y + i * theme::FONT.lineHeight, lines[i]);
  }
}

void drawIntro(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Penales");
  body = theme::drawSoftkeys(fb, body, "Jugar", "Atrás");
  char played[28], streak[28], saves[28], glove[28];
  snprintf(played, sizeof(played), "Partidas %u  Ganadas %u", rec.played,
           rec.won);
  snprintf(streak, sizeof(streak), "Racha %u  Mejor %u", rec.streak,
           rec.bestStreak);
  snprintf(saves, sizeof(saves), "Más atajadas: %u", rec.bestSaves);
  if (specials::owned(specials::Id::GoldenGlove)) {
    strlcpy(glove, "Guante de Oro: ¡tuyo!", sizeof(glove));
  } else {
    snprintf(glove, sizeof(glove), "Guante de Oro: %u atajadas",
             penalty::GOLDEN_GLOVE_SAVES);
  }
  // Cómo se tira: el medidor de los LEDs no se ve en la pantalla. El último
  // LED empieza en ~204 y afuera es > penalty::OVER (230).
  const char *const lines[] = {"Tú vs. la CPU, 5 tiros por lado",
                               "",
                               "Mantén A: se llenan los LEDs.",
                               "Suelta antes del último LED;",
                               "si se llenan, ¡se va afuera!",
                               "",
                               played,
                               streak,
                               saves,
                               "",
                               glove};
  constexpr uint8_t count = sizeof(lines) / sizeof(lines[0]);
  drawLines(fb, body, body.y + (body.h - count * theme::FONT.lineHeight) / 2,
            lines, count);
}

void drawFinal(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Final");
  body = theme::drawSoftkeys(fb, body, "Otra vez", "Salir");
  const bool won = match.playerWon();
  const gfx::Font &big = gfx::FONT_12X24B;
  char score[16], saves[24];
  snprintf(score, sizeof(score), "%u - %u", match.goals[0], match.goals[1]);
  snprintf(saves, sizeof(saves), "Atajadas: %u", match.saves);
  int16_t y = body.y + 16;
  theme::drawCentered(fb, body, y, won ? "¡GANASTE!" : "PERDISTE", Color::Black,
                      big);
  y += big.lineHeight + 4;
  theme::drawCentered(fb, body, y, score, Color::Black, big);
  y += big.lineHeight + 12;
  const char *const lines[] = {saves, newRecord ? "¡Nuevo récord!" : ""};
  drawLines(fb, body, y, lines, 2);
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  switch (phase.get()) {
  case Phase::Intro:
    drawIntro(fb, area);
    break;
  case Phase::Final:
    drawFinal(fb, area);
    break;
  default:
    drawPitch(fb, area);
    break;
  }
}

} // namespace

const Records &records() {
  load();
  return rec;
}

bool clearRecords() {
  if (storage::exists(FILE_NAME) && !storage::remove(FILE_NAME)) {
    return false;
  }
  rec = {};
  loaded = true;
  return true;
}

void setSeed(uint32_t value) { nextSeed = value; }

const app_manager::App APP = {"penales", false, onEnter, onExit,
                              onEvent,   draw,  tick};

} // namespace penalty_app
