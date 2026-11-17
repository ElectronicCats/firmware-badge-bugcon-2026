/**
 * @file app_manager.cpp
 * @brief Implementación de la pila de apps y de la barra de estado.
 */
#include "app_manager.h"

#include <Arduino.h>
#include <string.h>
#include <sys/time.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/buttons.h"
#include "../peripherals/epaper.h"
#include "../utils/log.h"
#include "led_fx.h"
#include "theme.h"

namespace app_manager {
namespace {

constexpr const char *TAG = "ui";

using gfx::Color;

// Color del destello de cada botón (mismo orden que buttons::Id); el LED es
// el índice del botón. A = aceptar en verde, B = atrás en rojo.
constexpr leds::Color WHITE = {255, 255, 255};
constexpr leds::Color TAP_COLORS[] = {
    WHITE, WHITE, WHITE, WHITE, {0, 255, 0}, {255, 0, 0}, {0, 64, 255}};
static_assert(sizeof(TAP_COLORS) / sizeof(TAP_COLORS[0]) ==
                  static_cast<size_t>(buttons::Id::Count),
              "un color por botón");

constexpr time_t SECONDS_PER_DAY = 24 * 60 * 60;
// Antes de esta fecha (2025-01-01) el reloj no se ha fijado: tras encender, la
// hora del sistema empieza en 1970.
constexpr time_t CLOCK_VALID = 1735689600;
// `ui time <h> <m>` sin fecha: el día E (2026-11-24).
constexpr time_t EVENT_DAY = 1795478400;

const App *const *table = nullptr;
size_t tableCount = 0;
const App *stack[cfg::ui::STACK_DEPTH] = {};
size_t stackDepth = 0;

bool paused_ = false;
bool dirty = false;
uint8_t heldMask = 0; // Botones presionados (bit = buttons::Id)
// millis() del último botón o de la última app abierta (reposo): una app que
// abre un evento (el marco por USB, el resultado IR) también tiene su tiempo.
uint32_t lastInputAt = 0;

// Pantalla: las apps dibujan negro sobre blanco, el formato de la e-paper.
uint8_t pixels[epaper::frameSize(cfg::epaper::WIDTH, cfg::epaper::HEIGHT)];
gfx::Framebuffer fb(pixels, cfg::epaper::WIDTH, cfg::epaper::HEIGHT);
bool sending = false; // Hay un cuadro en camino a la pantalla
uint32_t frameStartedAt = 0;
// La pantalla ya muestra el gafete al día. Si no, el siguiente cuadro de la
// raíz es completo: el parcial deja fantasmas de la pantalla anterior (la
// copa del arranque, el menú, un juego) alrededor del nickname.
bool rootShown = false;
bool fullFrame = false; // invalidate(true): el próximo cuadro es completo
// Se abrió o cerró una pantalla desde el último cuadro: si ya van muchos
// parciales, ese cuadro sale completo (la persona ya espera que cambie todo).
bool screenChanged = false;

// Barra de estado.
int8_t battery = -1;
bool irActive = false;
int32_t shownMinute = -1; // Minuto dibujado; -1 = "--:--"

// Avisos de notify(): el que está en la pila y los que esperan, en orden.
const App *noticeShown = nullptr;
const App *noticeQueue[cfg::ui::NOTICE_QUEUE] = {};
size_t noticeCount = 0;

Stats counters = {};

// Ms con cada app de la tabla arriba, desde el encendido o un reset (la
// memoria RTC sobrevive al deep sleep).
RTC_DATA_ATTR uint32_t appMs[cfg::ui::MAX_APPS] = {};
uint32_t countedAt = 0;

const App *top() { return stackDepth > 0 ? stack[stackDepth - 1] : nullptr; }

// La app de la tabla más arriba en la pila: un diálogo que no está en la
// tabla (el teclado de la estampa, el resultado IR) cuenta como la que lo
// abrió.
size_t shownApp() {
  for (size_t d = stackDepth; d-- > 0;) {
    for (size_t i = 0; i < tableCount; ++i) {
      if (stack[d] == table[i]) {
        return i;
      }
    }
  }
  return 0;
}

int32_t currentMinute() {
  tm now;
  return localTime(now) ? now.tm_hour * 60 + now.tm_min : -1;
}

void drawStatusBar() {
  const gfx::Font &font = theme::FONT;
  const int16_t w = fb.width();
  char text[8] = "--:--";
  shownMinute = currentMinute();
  if (shownMinute >= 0) {
    snprintf(text, sizeof(text), "%02ld:%02ld",
             static_cast<long>(shownMinute / 60),
             static_cast<long>(shownMinute % 60));
  }
  fb.drawText(0, 0, text, font, Color::Black);

  // Pila: cuerpo de 12x8 con borne a la derecha, relleno según el porcentaje;
  // a la altura de las mayúsculas de FONT (filas 2 a 9).
  int16_t x = w;
  if (battery >= 0) {
    x = w - 14;
    fb.drawRect(x, 2, 12, 8, Color::Black);
    fb.fillRect(x + 12, 4, 2, 4, Color::Black);
    fb.fillRect(x + 1, 3, battery * 10 / 100, 6, Color::Black);
  }
  if (irActive) {
    x -= gfx::Framebuffer::textWidth("IR", font) + 3;
    fb.drawText(x, 0, "IR", font, Color::Black);
  }
  fb.drawHLine(0, cfg::ui::BAR_HEIGHT - 2, w, Color::Black);
}

void render() {
  const App &app = *top();
  const uint32_t begin = micros();
  fb.fill(Color::White);
  Area area = {0, 0, fb.width(), fb.height()};
  if (app.statusBar) {
    drawStatusBar();
    area.y = cfg::ui::BAR_HEIGHT;
    area.h -= cfg::ui::BAR_HEIGHT;
  }
  if (app.draw != nullptr) {
    app.draw(fb, area);
  }
  counters.maxDrawUs =
      max(counters.maxDrawUs, static_cast<uint32_t>(micros() - begin));
  ++counters.frames;
}

// Respuesta inmediata: antes de que la app atienda el botón y de dibujar.
void feedback(const Event &event) {
  const led_fx::Effect fx = led_fx::current();
  if ((fx != led_fx::Effect::None && fx != led_fx::Effect::Tap) ||
      event.source >= static_cast<uint8_t>(buttons::Id::Count)) {
    return;
  }
  led_fx::tap(event.source, TAP_COLORS[event.source]);
  counters.lastFeedbackMs = millis() - event.timestamp;
  counters.maxFeedbackMs = max(counters.maxFeedbackMs, counters.lastFeedbackMs);
}

void onEvent(const Event &event, void *) {
  // Aun en pausa: si no, un botón soltado durante una prueba quedaría
  // "presionado".
  if (event.source < static_cast<uint8_t>(buttons::Id::Count)) {
    const uint8_t bit = 1u << event.source;
    if (event.type == EventType::ButtonPressed) {
      heldMask |= bit;
    } else if (event.type == EventType::ButtonReleased) {
      heldMask &= ~bit;
    }
  }
  const App *app = top();
  if (paused_ || app == nullptr) {
    return;
  }
  if (event.type != EventType::MotionDetected) {
    lastInputAt = millis();
  }
  if (event.type == EventType::ButtonPressed) {
    feedback(event);
  }
  if (app->onEvent != nullptr && app->onEvent(event)) {
    return;
  }
  const bool isB = event.source == static_cast<uint8_t>(buttons::Id::B);
  if (event.type == EventType::ButtonPressed && isB) {
    pop();
  } else if (event.type == EventType::ButtonLongPress && isB) {
    popToRoot();
  }
}

// Mi estampa cambió (USB, consola): el gafete y lo que la muestre. El
// nickname nuevo no debe quedar sobre el fantasma del anterior.
void onCardChanged(const Event &, void *) {
  dirty = true;
  rootShown = false;
}

} // namespace

bool init(const App *const *apps, size_t count) {
  if (apps == nullptr || count == 0 || count > cfg::ui::MAX_APPS) {
    return false;
  }
  table = apps;
  tableCount = count;
  countedAt = millis();
  const bool subscribed =
      event_bus::subscribe(EventType::ButtonPressed, onEvent) &&
      event_bus::subscribe(EventType::ButtonReleased, onEvent) &&
      event_bus::subscribe(EventType::ButtonLongPress, onEvent) &&
      event_bus::subscribe(EventType::MotionDetected, onEvent) &&
      event_bus::subscribe(EventType::Tap, onEvent) &&
      event_bus::subscribe(EventType::CardChanged, onCardChanged);
  push(*apps[0]);
  return subscribed;
}

bool open(const char *name) {
  for (size_t i = 0; i < tableCount; ++i) {
    if (strcmp(table[i]->name, name) == 0) {
      return push(*table[i]);
    }
  }
  return false;
}

bool push(const App &app) {
  if (stackDepth >= cfg::ui::STACK_DEPTH) {
    LOG_W(TAG, "pila llena: no se abre '%s'", app.name);
    return false;
  }
  stack[stackDepth++] = &app;
  lastInputAt = millis();
  LOG_D(TAG, "abre %s (%u)", app.name, static_cast<unsigned>(stackDepth));
  if (app.onEnter != nullptr) {
    app.onEnter();
  }
  dirty = true;
  screenChanged = true;
  return true;
}

bool notify(const App &app) {
  if (noticeShown == nullptr || top() != noticeShown) {
    if (!push(app)) {
      return false;
    }
    noticeShown = &app;
    return true;
  }
  if (&app == noticeShown) {
    return true; // Ya está arriba (la app redibuja lo nuevo)
  }
  for (size_t i = 0; i < noticeCount; ++i) {
    if (noticeQueue[i] == &app) {
      return true;
    }
  }
  if (noticeCount >= cfg::ui::NOTICE_QUEUE) {
    LOG_W(TAG, "cola de avisos llena: no se abre '%s'", app.name);
    return false;
  }
  noticeQueue[noticeCount++] = &app;
  LOG_D(TAG, "aviso %s en espera (%u)", app.name,
        static_cast<unsigned>(noticeCount));
  return true;
}

void pop() {
  if (stackDepth <= 1) {
    return;
  }
  const App &app = *stack[--stackDepth];
  LOG_D(TAG, "cierra %s", app.name);
  if (app.onExit != nullptr) {
    app.onExit();
  }
  dirty = true;
  screenChanged = true;
  if (&app == noticeShown) { // Sigue el siguiente aviso, si hay
    noticeShown = nullptr;
    if (noticeCount > 0) {
      const App &next = *noticeQueue[0];
      --noticeCount;
      memmove(noticeQueue, noticeQueue + 1, noticeCount * sizeof(*noticeQueue));
      notify(next);
    }
  }
}

void popToRoot() {
  noticeCount = 0;
  while (stackDepth > 1) {
    pop();
  }
}

void holdOpen() { lastInputAt = millis(); }

bool showRoot() {
  popToRoot();
  return showNow();
}

bool showNow() {
  if (!epaper::isPresent() || top() == nullptr) {
    return false;
  }
  while (epaper::busy()) { // El cuadro en camino usa `pixels`
    epaper::update();
    delay(cfg::epaper::POLL_PERIOD_MS);
  }
  render();
  dirty = false;
  sending = false;
  rootShown = epaper::show(pixels, true); // Completo: sin fantasmas en reposo
  if (!rootShown) {
    return false;
  }
  while (epaper::busy()) {
    epaper::update();
    delay(cfg::epaper::POLL_PERIOD_MS);
  }
  return true;
}

size_t depth() { return stackDepth; }

const App *at(size_t index) {
  return index < stackDepth ? stack[index] : nullptr;
}

void invalidate(bool full) {
  dirty = true;
  fullFrame |= full;
}

bool idle() { return !paused_ && !sending && !(dirty && epaper::isPresent()); }

bool isHeld(buttons::Id id) {
  return heldMask & (1u << static_cast<uint8_t>(id));
}

void setPaused(bool value) {
  if (value == paused_) {
    return;
  }
  paused_ = value;
  if (!paused_) {
    // La consola pudo dormir o resetear la pantalla, o cancelar el cuadro:
    // epaper::show() la despierta y el cuadro siguiente es completo.
    sending = false;
    dirty = true;
    rootShown = false;      // La consola pudo dejar su escena (gfx, qr)
    lastInputAt = millis(); // Los botones de la prueba no cuentan
  }
}

bool paused() { return paused_; }

void setBattery(int8_t percent) {
  battery = percent < 0 ? -1 : min<int8_t>(percent, 100);
  dirty = true;
}

void setIrActive(bool active) {
  irActive = active;
  dirty = true;
}

void setClock(uint8_t hours, uint8_t minutes) {
  const time_t now = time(nullptr);
  const time_t day =
      now >= CLOCK_VALID ? now - now % SECONDS_PER_DAY : EVENT_DAY;
  setTime(day + hours * 3600 + minutes * 60);
}

bool setTime(time_t local) {
  if (local < CLOCK_VALID) {
    return false;
  }
  const timeval tv = {local, 0};
  settimeofday(&tv, nullptr);
  dirty = true;
  return true;
}

bool localTime(tm &out) {
  const time_t now = time(nullptr);
  return now >= CLOCK_VALID && gmtime_r(&now, &out) != nullptr;
}

const gfx::Framebuffer &frame() { return fb; }

size_t appCount() { return tableCount; }

AppTime appTime(size_t index) {
  if (index >= tableCount) {
    return {"?", 0};
  }
  return {table[index]->name, appMs[index]};
}

Stats stats() {
  Stats s = counters;
  s.display = epaper::isPresent();
  return s;
}

void update() {
  const App *app = top();
  if (app == nullptr) {
    return;
  }
  // Incluye el light sleep (millis() sigue contando) y la UI en pausa.
  const uint32_t now = millis();
  appMs[shownApp()] += now - countedAt;
  countedAt = now;
  if (paused_) {
    return;
  }
  if (stackDepth > 1 && millis() - lastInputAt >= cfg::ui::IDLE_ROOT_MS) {
    LOG_I(TAG, "sin botones: regresa a %s", stack[0]->name);
    popToRoot();
    app = top();
  }
  if (app->tick != nullptr) {
    app->tick();
    app = top(); // El tick pudo cerrar la app (p. ej. boot deja el gafete)
  }
  if (sending && !epaper::busy()) {
    sending = false;
    counters.maxFrameMs = max(counters.maxFrameMs,
                              static_cast<uint32_t>(millis() - frameStartedAt));
  }
  if (app->statusBar && currentMinute() != shownMinute) {
    dirty = true; // Cambió el minuto del reloj
  }
  // Un refresco de la consola (`epd`, `gfx`, `qr`) también ocupa el panel.
  if (!dirty || sending || !epaper::isPresent() || epaper::busy()) {
    return;
  }
  dirty = false;
  frameStartedAt = millis();
  render();
  // Dentro de una app basta el parcial; al llegar al gafete, uno completo.
  const bool isRoot = app == stack[0];
  const bool atChange = screenChanged && epaper::partialsSinceFull() >=
                                             cfg::ui::FULL_AT_SCREEN_CHANGE;
  if (atChange) {
    LOG_D(TAG, "completo: cambio de pantalla");
  }
  sending =
      epaper::show(pixels, (isRoot && !rootShown) || fullFrame || atChange);
  fullFrame = false;
  screenChanged = false;
  rootShown = isRoot && (sending || rootShown);
}

} // namespace app_manager
