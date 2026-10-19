/**
 * @file desk.cpp
 * @brief Modo Escritorio: reloj, marco y temporizador con USB.
 */
#include "desk.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/buttons.h"
#include "../services/power.h"
#include "../services/slots.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"
#include "frame.h"

namespace desk {
namespace {

constexpr const char *TAG = "desk";

using app_manager::Area;
using buttons::Id;
using gfx::Color;

enum class View : uint8_t { Clock, Frame, Timer, Count };
constexpr const char *VIEW_TITLES[] = {"< Reloj >", "< Marco >",
                                       "< Temporizador >"};
constexpr const char *VIEW_NAMES[] = {"reloj", "marco", "temporizador"};

// Luz ambiental: A en el reloj y el marco pasa a la siguiente.
enum class Light : uint8_t { Off, Warm, White, Wave, Count };
constexpr const char *LIGHT_NAMES[] = {"apagada", "cálida", "blanca", "ola"};
constexpr leds::Color WARM = {255, 120, 30}; // ~2700 K con el brillo de led_fx
constexpr leds::Color WHITE = {255, 255, 255};

enum class Timer : uint8_t { Idle, Running, Done };

constexpr const char *DAYS[] = {"dom", "lun", "mar", "mié",
                                "jue", "vie", "sáb"};
constexpr const char *MONTHS[] = {"ene", "feb", "mar", "abr", "may", "jun",
                                  "jul", "ago", "sep", "oct", "nov", "dic"};

// Se conservan al regresar.
View view = View::Clock;
Light light = Light::Off;
uint8_t slot = 0;
uint8_t timerMin = cfg::desk::TIMER_MIN;

bool framed = false; // El marco tiene una imagen cargada
Timer timer = Timer::Idle;
uint32_t timerStartedAt = 0;
int32_t shown = -1; // Minuto del reloj o minutos restantes en pantalla

// Cifras al doble de FONT_16X32B (64 px de alto). El texto se dibuja en un
// búfer chico y cada píxel negro se copia como un cuadro de 2×2.
constexpr int16_t HUGE_W = 104; // Hasta 6 caracteres de 16 px
uint8_t hugeBits[(HUGE_W + 7) / 8 * 32];

void drawHuge(gfx::Framebuffer &fb, const Area &area, int16_t y,
              const char *text) {
  const gfx::Font &font = gfx::FONT_16X32B;
  gfx::Framebuffer small(hugeBits, HUGE_W, font.lineHeight);
  small.fill(Color::White);
  small.drawText(0, 0, text, font, Color::Black);
  const int16_t w =
      min<int16_t>(gfx::Framebuffer::textWidth(text, font), HUGE_W);
  const int16_t left = area.x + (area.w - 2 * w) / 2;
  for (int16_t sy = 0; sy < font.lineHeight; ++sy) {
    for (int16_t sx = 0; sx < w; ++sx) {
      if (!small.getPixel(sx, sy)) {
        fb.fillRect(left + 2 * sx, y + 2 * sy, 2, 2, Color::Black);
      }
    }
  }
}

uint32_t timerLeftMs() {
  const uint32_t total = timerMin * 60000u;
  const uint32_t elapsed = millis() - timerStartedAt;
  return elapsed < total ? total - elapsed : 0;
}

// Minutos que se muestran: los restantes redondeados hacia arriba.
int32_t timerShownMin() {
  return timer == Timer::Running ? (timerLeftMs() + 59999) / 60000 : timerMin;
}

int32_t clockMinute() {
  tm now;
  return app_manager::localTime(now) ? now.tm_hour * 60 + now.tm_min : -1;
}

void applyLight() {
  switch (light) {
  case Light::Off:
    led_fx::stop();
    break;
  case Light::Warm:
    led_fx::fill(WARM);
    break;
  case Light::White:
    led_fx::fill(WHITE);
    break;
  default:
    led_fx::play(led_fx::Effect::Wave);
    break;
  }
}

// Siguiente slot con imagen a partir de `from` en la dirección `step`
// (incluido `from` si step = 0); NONE si no hay ninguna.
uint8_t findSlot(uint8_t from, int step) {
  for (int i = 0; i < cfg::slots::COUNT; ++i) {
    const int offset = step == 0 ? i : step * (i + 1);
    const uint8_t n = (from + 2 * cfg::slots::COUNT + offset) %
                      cfg::slots::COUNT;
    if (slots::exists(n)) {
      return n;
    }
  }
  return slots::NONE;
}

void showSlot(uint8_t n) {
  if (n != slots::NONE) {
    slot = n;
  }
  framed = frame::show(n);
  LOG_I(TAG, "marco slot=%d", framed ? slot : -1);
}

void setView(View next) {
  if (view == View::Frame && next != View::Frame) {
    frame::show(slots::NONE); // INFO ya no lo cuenta como mostrado
  }
  view = next;
  shown = -1;
  if (view == View::Frame) {
    showSlot(findSlot(slot, 0));
  }
  LOG_I(TAG, "vista %s", VIEW_NAMES[static_cast<uint8_t>(view)]);
  app_manager::invalidate(true); // Sin fantasmas de la vista anterior
}

void stopTimer() {
  timer = Timer::Idle;
  applyLight();
  app_manager::invalidate();
}

void onEnter() { setView(view); }

// Al salir apaga los LEDs (luz, medidor, alarma o el `LED` de la PC) y
// cancela el temporizador.
void onExit() {
  if (view == View::Frame) {
    frame::show(slots::NONE);
  }
  timer = Timer::Idle;
  led_fx::stop();
}

void drawClock(gfx::Framebuffer &fb, const Area &body) {
  tm now;
  const bool set = app_manager::localTime(now);
  char text[24] = "--:--";
  shown = set ? now.tm_hour * 60 + now.tm_min : -1;
  if (set) {
    snprintf(text, sizeof(text), "%02d:%02d", now.tm_hour, now.tm_min);
  }
  const int16_t top = body.y + (body.h - 64 - 2 * 20) / 2;
  drawHuge(fb, body, top, text);
  const gfx::Font &font = gfx::FONT_10X20B;
  if (set) {
    snprintf(text, sizeof(text), "%s %d %s %d", DAYS[now.tm_wday],
             now.tm_mday, MONTHS[now.tm_mon], now.tm_year + 1900);
    theme::drawCentered(fb, body, top + 72, text, Color::Black, font);
  } else {
    theme::drawCentered(fb, body, top + 72, "Fija la hora por USB:");
    theme::drawCentered(fb, body, top + 72 + theme::FONT.lineHeight,
                        "badge_usb.py time");
  }
}

void drawTimer(gfx::Framebuffer &fb, const Area &body) {
  const int16_t top = body.y + (body.h - 64 - 2 * 20) / 2;
  if (timer == Timer::Done) {
    theme::drawBigText(fb, body, "¡Tiempo!");
    return;
  }
  shown = timerShownMin();
  char text[8];
  snprintf(text, sizeof(text), "%ld", static_cast<long>(shown));
  drawHuge(fb, body, top, text);
  theme::drawCentered(fb, body, top + 72,
                      timer == Timer::Running ? "min restantes"
                      : shown == 1            ? "minuto"
                                              : "minutos",
                      Color::Black, gfx::FONT_10X20B);
  if (timer == Timer::Idle) {
    theme::drawCentered(fb, body, top + 72 + 24, "Arriba/Abajo: minutos");
  }
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  if (view == View::Frame && framed) {
    frame::draw(fb, area); // Pantalla completa, sin barras
    return;
  }
  Area body = theme::drawTitle(fb, area,
                               VIEW_TITLES[static_cast<uint8_t>(view)]);
  const char *a = "Luz";
  if (view == View::Timer) {
    a = timer == Timer::Idle ? "Iniciar"
                             : (timer == Timer::Running ? "Parar" : "OK");
  }
  body = theme::drawSoftkeys(fb, body, a, "Salir");
  switch (view) {
  case View::Clock:
    drawClock(fb, body);
    break;
  case View::Timer:
    drawTimer(fb, body);
    break;
  default: {
    const int16_t y = body.y + body.h / 2 - theme::FONT.lineHeight;
    theme::drawCentered(fb, body, y, "Sin imagen");
    theme::drawCentered(fb, body, y + theme::FONT.lineHeight,
                        "Súbelas con el configurador");
    break;
  }
  }
}

bool onEvent(const Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
  if (timer == Timer::Done) { // Cualquier botón calla la alarma
    LOG_I(TAG, "alarma vista");
    stopTimer();
    return true;
  }
  const uint8_t count = static_cast<uint8_t>(View::Count);
  switch (id) {
  case Id::Left:
  case Id::Right:
    setView(static_cast<View>((static_cast<uint8_t>(view) +
                               (id == Id::Left ? count - 1 : 1)) %
                              count));
    return true;
  case Id::Up:
  case Id::Down:
    if (view == View::Frame) {
      showSlot(findSlot(slot, id == Id::Up ? -1 : 1));
    } else if (view == View::Timer && timer == Timer::Idle) {
      timerMin = constrain(timerMin + (id == Id::Up ? 1 : -1), 1,
                           cfg::desk::TIMER_MAX_MIN);
      app_manager::invalidate();
    }
    return true;
  case Id::A:
    if (view != View::Timer) {
      light = static_cast<Light>((static_cast<uint8_t>(light) + 1) %
                                 static_cast<uint8_t>(Light::Count));
      LOG_I(TAG, "luz %s", LIGHT_NAMES[static_cast<uint8_t>(light)]);
      applyLight();
    } else if (timer == Timer::Idle) {
      timer = Timer::Running;
      timerStartedAt = millis();
      LOG_I(TAG, "temporizador %u min", timerMin);
      app_manager::invalidate();
    } else {
      LOG_I(TAG, "temporizador parado");
      stopTimer();
    }
    return true;
  default:
    return false; // B: atrás
  }
}

void tick() {
  if (power::state() == power::State::Usb) {
    app_manager::holdOpen(); // Con USB no regresa al gafete
  }
  if (timer == Timer::Running) {
    const uint32_t left = timerLeftMs();
    if (left == 0) {
      timer = Timer::Done;
      LOG_I(TAG, "fin del temporizador");
      led_fx::play(led_fx::Effect::Wave);
      app_manager::invalidate();
      return;
    }
    led_fx::meter(left * 255ull / (timerMin * 60000u));
  }
  if ((view == View::Clock && clockMinute() != shown) ||
      (view == View::Timer && timer == Timer::Running &&
       timerShownMin() != shown)) {
    app_manager::invalidate();
  }
}

// UPLD/SHOW/CLR por USB con el escritorio arriba: la imagen va al marco.
void onShowRequested(const Event &event, void *) {
  if (app_manager::at(app_manager::depth() - 1) != &APP) {
    return; // apps/frame la abre
  }
  if (view == View::Frame) {
    showSlot(event.source); // CLR (NONE): marco en blanco
  } else if (event.source != slots::NONE) {
    slot = event.source;
    setView(View::Frame);
  }
}

} // namespace

const app_manager::App APP = {"escritorio", false, onEnter, onExit,
                              onEvent,      draw,  tick};

bool init() {
  return event_bus::subscribe(EventType::ImageShowRequested, onShowRequested);
}

} // namespace desk
