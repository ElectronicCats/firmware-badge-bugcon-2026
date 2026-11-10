/**
 * @file qa.cpp
 * @brief App qa de producción y badge dorado.
 */
#include "qa.h"

#include <Arduino.h>
#include <esp_random.h>
#include <stdarg.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/buttons.h"
#include "../peripherals/epaper.h"
#include "../peripherals/leds.h"
#include "../sensors/accelerometer.h"
#include "../services/ir_link.h"
#include "../services/power.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"

namespace qa {
namespace {

namespace bc = cfg::bringup;
using app_manager::Area;
using gfx::Color;

enum Step : uint8_t { BTN, LED, ACC, EPD, IR, DONE };
constexpr const char *NAMES[] = {"btn", "led", "acc", "epd", "ir"};
constexpr const char *LABELS[] = {"Botones", "LEDs", "Acelerómetro", "E-paper",
                                  "IR"};

enum Result : uint8_t { PENDING, PASS, FAIL };
constexpr const char *RESULT_NAMES[] = {"--", "PASS", "FAIL"};

constexpr size_t BUTTON_COUNT = static_cast<size_t>(buttons::Id::Count);
constexpr uint8_t ALL_BUTTONS = (1u << BUTTON_COUNT) - 1;
constexpr leds::Color RGB[] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}};

// PING de QA: "QA?" + nonce; el dorado devuelve "QA!" con el mismo seq y
// nonce.
constexpr size_t IR_BYTES = 7;
constexpr char ASK = '?';
constexpr char ECHO = '!';

// EPD: esperar la UI quieta, refresco del tablero, respuesta del operador.
enum class Epd : uint8_t { WaitIdle, Refresh, Confirm };

bool running = false; // La app qa está abierta
Step step = DONE;
Result results[DONE] = {};
uint32_t stepAt = 0;

uint8_t released = 0; // btn: botones presionados y soltados
uint8_t ledColor = 0;
uint32_t ledAt = 0;
bool ledShowOk = true;
Epd epd = Epd::WaitIdle;
int32_t refreshMs = -1;

uint8_t irSent = 0;
uint8_t irEchoes = 0;
bool irWaiting = false;
ir_frame::Frame irAsk = {};

bool golden = false; // La pantalla del badge dorado está abierta
uint32_t goldenEchoes = 0;
uint32_t drawnEchoes = 0;
bool replyPending = false;
ir_frame::Frame reply = {};

ir_link::Observer previous = nullptr; // La consola (bringup)

bool expired(uint32_t ms) { return millis() - stepAt >= ms; }

void listButtons(uint8_t mask, char *out, size_t size) {
  out[0] = '\0';
  for (size_t i = 0; i < BUTTON_COUNT; ++i) {
    if (mask & (1u << i)) {
      strlcat(out, buttons::name(static_cast<buttons::Id>(i)), size);
      strlcat(out, " ", size);
    }
  }
}

void begin(Step next);

void finish(bool pass, const char *fmt, ...) {
  char detail[96];
  va_list args;
  va_start(args, fmt);
  vsnprintf(detail, sizeof(detail), fmt, args);
  va_end(args);
  results[step] = pass ? PASS : FAIL;
  Serial.printf("RESULT qa_%s %s %s\r\n", NAMES[step], pass ? "PASS" : "FAIL",
                detail);
  begin(static_cast<Step>(step + 1));
}

void printSummary() {
  bool pass = true;
  char line[96] = "";
  for (uint8_t i = 0; i < DONE; ++i) {
    pass &= results[i] == PASS;
    char item[16];
    snprintf(item, sizeof(item), " %s=%s", NAMES[i], RESULT_NAMES[results[i]]);
    strlcat(line, item, sizeof(line));
  }
  Serial.printf("RESULT qa %s%s\r\n", pass ? "PASS" : "FAIL", line);
  led_fx::play(pass ? led_fx::Effect::Goal : led_fx::Effect::Error);
}

void begin(Step next) {
  step = next;
  stepAt = millis();
  app_manager::invalidate();
  switch (step) {
  case BTN:
    released = 0;
    Serial.printf("QA presiona y suelta los %u botones (%lu s)\r\n",
                  static_cast<unsigned>(BUTTON_COUNT),
                  static_cast<unsigned long>(bc::BUTTON_TEST_MS / 1000));
    break;
  case LED:
    led_fx::stop();
    leds::setBrightness(cfg::leds::DEFAULT_BRIGHTNESS);
    ledColor = 0;
    ledAt = millis() - bc::LED_STEP_MS; // Primer color de inmediato
    ledShowOk = true;
    Serial.println("QA ¿rojo, verde y azul en los 6 LEDs? A = sí, B = no");
    break;
  case ACC:
    if (!accelerometer::isPresent()) {
      finish(false, "LIS2DH no responde en 0x18/0x19");
    } else if (!accelerometer::verifyConfig()) {
      finish(false, "addr=0x%02X WHO_AM_I o configuración distintos",
             accelerometer::address());
    } else {
      finish(true, "addr=0x%02X WHO_AM_I ok", accelerometer::address());
    }
    break;
  case EPD:
    epd = Epd::WaitIdle;
    refreshMs = -1;
    break;
  case IR:
    irSent = irEchoes = 0;
    irWaiting = false;
    Serial.println("QA apunta el badge al badge dorado");
    break;
  case DONE:
    printSummary();
    break;
  }
}

// --- Pasos -------------------------------------------------------------------
void tickLeds() {
  if (expired(bc::CONFIRM_TIMEOUT_MS)) {
    led_fx::stop();
    finish(false, "sin confirmación del operador");
  } else if (millis() - ledAt >= bc::LED_STEP_MS) {
    ledAt = millis();
    leds::fill(RGB[ledColor]);
    ledShowOk &= leds::show();
    ledColor = (ledColor + 1) % 3;
  }
}

void tickEpaper() {
  switch (epd) {
  case Epd::WaitIdle:
    if (!app_manager::idle()) {
      return; // El cuadro del paso anterior sigue en camino
    }
    // Reset y configuración: falla si BUSY flota o no se libera. El siguiente
    // cuadro (el tablero) es un refresco completo.
    if (!epaper::init()) {
      finish(false, "sin panel o BUSY no se libera tras el reset");
      return;
    }
    epd = Epd::Refresh;
    stepAt = millis();
    app_manager::invalidate();
    break;
  case Epd::Refresh:
    if (refreshMs >= 0) {
      if (refreshMs < static_cast<int32_t>(bc::EPD_REFRESH_MIN_MS) ||
          refreshMs > static_cast<int32_t>(bc::EPD_REFRESH_MAX_MS)) {
        finish(false, "refresco=%ld ms (esperado %lu-%lu)",
               static_cast<long>(refreshMs),
               static_cast<unsigned long>(bc::EPD_REFRESH_MIN_MS),
               static_cast<unsigned long>(bc::EPD_REFRESH_MAX_MS));
        return;
      }
      epd = Epd::Confirm;
      stepAt = millis();
      Serial.printf("QA refresco=%ld ms; ¿tablero completo? A = sí, B = no\r\n",
                    static_cast<long>(refreshMs));
    } else if (expired(cfg::epaper::BUSY_TIMEOUT_MS + 1000)) {
      finish(false, "el refresco no terminó (BUSY atascado)");
    }
    break;
  case Epd::Confirm:
    if (expired(bc::CONFIRM_TIMEOUT_MS)) {
      finish(false, "refresco=%ld ms, sin confirmación del operador",
             static_cast<long>(refreshMs));
    }
    break;
  }
}

void tickIr() {
  if (irWaiting && millis() - stepAt < cfg::qa::IR_REPLY_MS) {
    return;
  }
  irWaiting = false;
  if (irEchoes >= cfg::qa::IR_ECHOES || irSent >= cfg::qa::IR_TRIES) {
    finish(irEchoes >= cfg::qa::IR_ECHOES, "ecos=%u/%u%s", irEchoes, irSent,
           irEchoes == 0 && ir_link::carrier() != 0
               ? " (¿badge dorado? en el DevKit con puente: 'ir carrier 0')"
               : "");
    return;
  }
  irAsk = {};
  irAsk.type = ir_frame::Type::Ping;
  irAsk.seq = irSent;
  irAsk.length = IR_BYTES;
  const uint32_t nonce = esp_random();
  memcpy(irAsk.payload, "QA", 2);
  irAsk.payload[2] = ASK;
  memcpy(irAsk.payload + 3, &nonce, sizeof(nonce));
  if (!ir_link::sendFrame(irAsk)) {
    return; // IR ocupado: en la siguiente vuelta
  }
  ++irSent;
  irWaiting = true;
  stepAt = millis();
  app_manager::invalidate();
}

// --- Eventos -----------------------------------------------------------------
void onIrFrame(const uint16_t *d, size_t n, ir_frame::Status status,
               const ir_frame::Frame &frame) {
  if (status == ir_frame::Status::Ok && frame.type == ir_frame::Type::Ping &&
      frame.length == IR_BYTES && memcmp(frame.payload, "QA", 2) == 0) {
    if (frame.payload[2] == ASK && golden) {
      reply = frame;
      reply.payload[2] = ECHO;
      replyPending = true;
    } else if (frame.payload[2] == ECHO && running && step == IR && irWaiting &&
               frame.seq == irAsk.seq &&
               memcmp(frame.payload + 3, irAsk.payload + 3, IR_BYTES - 3) ==
                   0) {
      ++irEchoes;
      irWaiting = false;
      app_manager::invalidate();
    }
  }
  if (previous != nullptr) {
    previous(d, n, status, frame);
  }
}

void onDisplayDone(const Event &event, void *) {
  if (running && step == EPD && epd == Epd::Refresh) {
    refreshMs = event.value;
  }
}

bool onEvent(const Event &event) {
  if (event.type == EventType::MotionDetected) {
    return false;
  }
  const auto id = static_cast<buttons::Id>(event.source);
  const bool pressed = event.type == EventType::ButtonPressed;
  if (step == DONE) {
    if (pressed && id == buttons::Id::A) {
      memset(results, 0, sizeof(results));
      begin(BTN);
      return true;
    }
    return false; // B sale
  }
  if (step == BTN && event.type == EventType::ButtonReleased) {
    released |= 1u << event.source;
    app_manager::invalidate();
    if (released == ALL_BUTTONS) {
      finish(true, "7/7");
    }
  } else if (pressed && (id == buttons::Id::A || id == buttons::Id::B)) {
    const bool yes = id == buttons::Id::A;
    if (step == LED) {
      led_fx::stop();
      finish(yes && ledShowOk, !ledShowOk ? "rmtWrite falló"
                               : yes      ? "visual ok"
                                          : "el operador reportó falla");
    } else if (step == EPD && epd == Epd::Confirm) {
      finish(yes, "refresco=%ld ms%s", static_cast<long>(refreshMs),
             yes ? "" : ", el operador reportó falla");
    }
  }
  return true; // B no sale a media prueba
}

// --- App qa ------------------------------------------------------------------
void onEnter() {
  running = true;
  memset(results, 0, sizeof(results));
  Serial.printf("QA inicio fw=%s\r\n", cfg::fw::VERSION);
  begin(BTN);
}

void onExit() {
  running = false;
  step = DONE;
  led_fx::stop();
}

void tick() {
  app_manager::holdOpen(); // Sin regreso al gafete a media prueba
  switch (step) {
  case BTN:
    if (expired(bc::BUTTON_TEST_MS)) {
      char missing[48];
      listButtons(ALL_BUTTONS & ~released, missing, sizeof(missing));
      finish(false, "faltan: %s", missing);
    }
    break;
  case LED:
    tickLeds();
    break;
  case EPD:
    tickEpaper();
    break;
  case IR:
    tickIr();
    break;
  default:
    break;
  }
}

// Tablero de 16 px con la celda superior izquierda en negro (origen), como
// `epd` de la consola, y la pregunta en un recuadro al centro.
void drawPattern(gfx::Framebuffer &fb) {
  constexpr int16_t CELL = 16;
  for (int16_t y = 0; y < fb.height(); y += CELL) {
    for (int16_t x = 0; x < fb.width(); x += CELL) {
      if ((x / CELL + y / CELL) % 2 == 0) {
        fb.fillRect(x, y, CELL, CELL, Color::Black);
      }
    }
  }
  const gfx::Font &font = theme::FONT;
  const Area box = {24, static_cast<int16_t>(fb.height() / 2 - font.lineHeight),
                    static_cast<int16_t>(fb.width() - 48),
                    static_cast<int16_t>(2 * font.lineHeight + 4)};
  fb.fillRect(box.x, box.y, box.w, box.h, Color::White);
  fb.drawRect(box.x, box.y, box.w, box.h, Color::Black);
  theme::drawCentered(fb, box, box.y + 2, "¿Tablero completo?");
  theme::drawCentered(fb, box, box.y + 2 + font.lineHeight, "A sí   B no");
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  if (step == EPD && epd != Epd::WaitIdle) {
    drawPattern(fb);
    return;
  }
  const gfx::Font &font = theme::FONT;
  Area body = theme::drawTitle(fb, area, "QA de fábrica");
  if (step == DONE) {
    body = theme::drawSoftkeys(fb, body, "Repetir", "Salir");
  } else if (step == LED) { // La pregunta de la pantalla va en el tablero
    body = theme::drawSoftkeys(fb, body, "Sí", "No");
  }
  int16_t y = body.y + 2;
  if (step != DONE) { // Primera línea: cómo salir de una QA abierta por error
    theme::drawCentered(fb, body, y, "Salir: apaga y enciende");
    y += font.lineHeight;
  }
  for (uint8_t i = 0; i < DONE; ++i) {
    fb.drawText(body.x + 4, y, LABELS[i], font, Color::Black);
    const char *state = i == step               ? ">>"
                        : results[i] == PENDING ? ""
                                                : RESULT_NAMES[results[i]];
    fb.drawText(body.x + body.w - 4 - gfx::Framebuffer::textWidth(state, font),
                y, state, font, Color::Black);
    y += font.lineHeight;
  }
  y += font.lineHeight / 2;
  char text[48] = "";
  switch (step) {
  case BTN:
    theme::drawCentered(fb, body, y, "Presiona y suelta");
    listButtons(ALL_BUTTONS & ~released, text, sizeof(text));
    theme::drawCentered(fb, body, y + font.lineHeight, text);
    break;
  case LED:
    theme::drawCentered(fb, body, y, "¿Rojo, verde y azul");
    theme::drawCentered(fb, body, y + font.lineHeight, "en los 6 LEDs?");
    break;
  case ACC: // Instantáneo: nunca queda en pantalla
  case EPD:
    theme::drawCentered(fb, body, y, "Refrescando...");
    break;
  case IR:
    theme::drawCentered(fb, body, y, "Apunta al badge dorado");
    snprintf(text, sizeof(text), "ecos %u/%u (envíos %u/%u)", irEchoes,
             cfg::qa::IR_ECHOES, irSent, cfg::qa::IR_TRIES);
    theme::drawCentered(fb, body, y + font.lineHeight, text);
    break;
  case DONE: {
    bool pass = true;
    for (Result r : results) {
      pass &= r == PASS;
    }
    const Area box = {body.x, y, body.w,
                      static_cast<int16_t>(body.y + body.h - y)};
    theme::drawBigText(fb, box, pass ? "PASS" : "FAIL");
    break;
  }
  }
}

// --- Badge dorado ------------------------------------------------------------
void onEnterGolden() {
  golden = true;
  goldenEchoes = drawnEchoes = 0;
  ir_link::setLoopback(true, false); // DevKit: el puente trae el PING propio
  Serial.println("QA badge dorado: devuelvo los PING de QA");
}

void onExitGolden() {
  golden = false;
  replyPending = false;
  ir_link::setLoopback(false, false);
}

void tickGolden() {
  app_manager::holdOpen();
  if (goldenEchoes != drawnEchoes) {
    drawnEchoes = goldenEchoes;
    app_manager::invalidate();
  }
}

void drawGolden(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Badge dorado");
  body = theme::drawSoftkeys(fb, body, nullptr, "Salir");
  const gfx::Font &font = theme::FONT;
  char count[12];
  snprintf(count, sizeof(count), "%lu",
           static_cast<unsigned long>(drawnEchoes));
  const Area box = {body.x, body.y, body.w,
                    static_cast<int16_t>(body.h - font.lineHeight)};
  theme::drawBigText(fb, box, count);
  theme::drawCentered(fb, body, body.y + body.h - font.lineHeight,
                      "ecos devueltos");
}

} // namespace

// Pantalla completa: el tablero de la e-paper la ocupa toda.
const app_manager::App APP = {"qa",    false, onEnter, onExit,
                              onEvent, draw,  tick};
const app_manager::App GOLDEN = {"qa_gold",    true,    onEnterGolden,
                                 onExitGolden, nullptr, drawGolden,
                                 tickGolden};

bool init() {
  previous = ir_link::observer();
  ir_link::setObserver(onIrFrame);
  return event_bus::subscribe(EventType::DisplayRefreshDone, onDisplayDone);
}

void update() {
  if (running || golden) {
    power::holdAwake(power::Hold::Qa);
  } else {
    power::release(power::Hold::Qa);
  }
  // El PING llegó en el despacho de eventos; se contesta cuando el IR está
  // libre (en el DevKit, al terminar la transmisión del propio PING).
  if (replyPending && !ir_link::transmitting() && ir_link::sendFrame(reply)) {
    replyPending = false;
    ++goldenEchoes;
  }
}

bool bootCombo() {
  const uint32_t start = millis();
  while (digitalRead(cfg::pins::BTN_A) == LOW &&
         digitalRead(cfg::pins::BTN_B) == LOW) {
    if (millis() - start >= cfg::qa::BOOT_HOLD_MS) {
      return true;
    }
    delay(10);
  }
  return false;
}

} // namespace qa
