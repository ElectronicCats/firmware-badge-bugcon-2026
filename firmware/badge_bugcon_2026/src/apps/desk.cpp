/**
 * @file desk.cpp
 * @brief Modo Escritorio: reloj, marco, temporizador y tokens con USB.
 */
#include "desk.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/buttons.h"
#include "../services/power.h"
#if BADGE_SDR
#include "../services/sdr/sdr_rx.h"
#endif
#include "../services/slots.h"
#include "../services/usb_protocol.h"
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

enum class View : uint8_t {
  Clock,
  Frame,
  Timer,
  Tokens,
#if BADGE_SDR
  Sdr, // Tarjeta de entrada: A abre la app sdr
#endif
  Count
};
// El título lleva "< 1/4 >": dice que hay más vistas y que ←/→ las recorren.
constexpr const char *VIEW_TITLES[] = {"Reloj", "Marco", "Temporizador",
                                       "Tokens de IA",
#if BADGE_SDR
                                       "SDR",
#endif
};
constexpr const char *VIEW_NAMES[] = {"reloj", "marco", "temporizador",
                                      "tokens",
#if BADGE_SDR
                                      "sdr",
#endif
};
static_assert(sizeof(VIEW_NAMES) / sizeof(VIEW_NAMES[0]) ==
                  static_cast<size_t>(View::Count),
              "un nombre por vista");

// Luz ambiental: A en el reloj y el marco pasa a la siguiente.
enum class Light : uint8_t { Off, Warm, White, Wave, Count };
constexpr const char *LIGHT_NAMES[] = {"apagada", "cálida", "blanca", "ola"};
constexpr leds::Color WARM = {255, 120, 30}; // ~2700 K con el brillo de led_fx
constexpr leds::Color WHITE = {255, 255, 255};
constexpr leds::Color RED = {255, 0, 0};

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

bool framed = false;    // El marco tiene una imagen cargada
bool frameKeys = false; // Softkeys sobre la imagen hasta el siguiente botón
Timer timer = Timer::Idle;
uint32_t timerStartedAt = 0;
int32_t shown = -1; // Minuto del reloj o minutos restantes en pantalla

// Vista Tokens: la página (↑/↓), lo dibujado de ella
// (usb_protocol::Tokens::changes) y cuándo, y el medidor de LEDs con la meta
// (A lo prende y apaga).
uint8_t page = 0;
uint32_t tokensShown = 0;
uint32_t tokensDrawnAt = 0;
bool staleShown = false;
bool meterOn = true;
constexpr int16_t LEDS_UNSET = -2; // Fuerza a aplicar los LEDs en el tick
constexpr int16_t LEDS_FULL = 256; // Meta alcanzada: los 6 en rojo
int16_t tokenLeds = LEDS_UNSET;    // -1 apagados, 0-255 medidor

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

uint64_t tokensToday(const usb_protocol::Tokens &t) {
  return t.input + t.output + t.cacheRead + t.cacheWrite;
}

// La hora de llegada, si el reloj del badge sirve (lo fija TIME por USB).
bool tokensAt(const usb_protocol::Tokens *t, tm &out) {
  return t != nullptr && gmtime_r(&t->at, &out) != nullptr &&
         out.tm_year + 1900 >= 2025;
}

// "Sin actualizar" solo con el reloj del badge fijado: sin reloj no se puede
// saber si los datos son viejos (ni la hora de llegada sirve).
bool tokensStale(const usb_protocol::Tokens *t) {
  tm now, at;
  if (!tokensAt(t, at) || !app_manager::localTime(now)) {
    return false;
  }
  return time(nullptr) - t->at >= cfg::desk::TOKENS_STALE_MIN * 60;
}

// La página en pantalla; nullptr sin datos (nada llegó desde el arranque).
const usb_protocol::Tokens *currentTokens() {
  const uint8_t pages = usb_protocol::tokenPages();
  if (pages == 0) {
    return nullptr;
  }
  if (page >= pages) {
    page = 0;
  }
  return &usb_protocol::tokens(page);
}

// 845, 8.4k, 845k, 1.2M...: hacia abajo, así nunca dice "1000k".
void formatCount(char *out, size_t size, uint64_t n) {
  constexpr const char UNITS[] = " kMGTPE";
  uint8_t unit = 0;
  uint64_t scale = 1;
  while (n / scale >= 1000 && unit < sizeof(UNITS) - 2) {
    scale *= 1000;
    ++unit;
  }
  const unsigned whole = n / scale;
  if (unit == 0) {
    snprintf(out, size, "%u", whole);
  } else if (whole < 10) {
    snprintf(out, size, "%u.%u%c", whole,
             static_cast<unsigned>(n % scale * 10 / scale), UNITS[unit]);
  } else {
    snprintf(out, size, "%u%c", whole, UNITS[unit]);
  }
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
    const uint8_t n =
        (from + 2 * cfg::slots::COUNT + offset) % cfg::slots::COUNT;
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
  // La vista Tokens usa los LEDs para el medidor; las demás, la luz ambiental
  // (el temporizador en marcha los conserva).
  if (next == View::Tokens) {
    tokenLeds = LEDS_UNSET;
  } else if (view == View::Tokens && timer == Timer::Idle) {
    applyLight();
  }
  view = next;
  shown = -1;
  if (view == View::Frame) {
    showSlot(findSlot(slot, 0));
    frameKeys = true; // Que se vea cómo salir
  }
  LOG_I(TAG, "vista %s", VIEW_NAMES[static_cast<uint8_t>(view)]);
  app_manager::invalidate(true); // Sin fantasmas de la vista anterior
}

void stopTimer() {
  timer = Timer::Idle;
  if (view == View::Tokens) {
    tokenLeds = LEDS_UNSET;
  } else {
    applyLight();
  }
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
    snprintf(text, sizeof(text), "%s %d %s %d", DAYS[now.tm_wday], now.tm_mday,
             MONTHS[now.tm_mon], now.tm_year + 1900);
    theme::drawCentered(fb, body, top + 72, text, Color::Black, font);
  } else {
    theme::drawCentered(fb, body, top + 72, "Pídela en la mesa de soporte");
    theme::drawCentered(fb, body, top + 72 + theme::FONT.lineHeight,
                        "o fíjala por USB (badge_usb.py)");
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

void drawTokens(gfx::Framebuffer &fb, const Area &body) {
  const usb_protocol::Tokens *current = currentTokens();
  tokensShown = current != nullptr ? current->changes : 0;
  tokensDrawnAt = millis();
  staleShown = tokensStale(current);
  const int16_t line = theme::FONT.lineHeight;
  if (current == nullptr) {
    // Sin datos todavía: qué hacer (la PC manda los números con el script).
    const int16_t y = body.y + (body.h - 3 * line) / 2;
    theme::drawCentered(fb, body, y, "Sin datos");
    theme::drawCentered(fb, body, y + line, "Conecta la PC");
    theme::drawCentered(fb, body, y + 2 * line, "ai_tokens.py");
    return;
  }
  const usb_protocol::Tokens &t = *current;
  char text[48];
  constexpr int16_t ROWS = 5;
  int16_t y =
      body.y + (body.h - (line + 2 + 64 + 2 + line + 4 + ROWS * line)) / 2;
  // Herramienta o modelo; con varias páginas, cuál de cuántas (↑/↓).
  const uint8_t pages = usb_protocol::tokenPages();
  if (pages > 1) {
    snprintf(text, sizeof(text), "%s (%u/%u)", t.name, page + 1, pages);
  } else {
    snprintf(text, sizeof(text), "%s", t.name);
  }
  theme::drawCentered(fb, body, y, text);
  y += line + 2;
  formatCount(text, sizeof(text), tokensToday(t));
  drawHuge(fb, body, y, text);
  y += 64 + 2;
  char when[6] = "--:--";
  tm at;
  if (tokensAt(&t, at)) {
    snprintf(when, sizeof(when), "%02d:%02d", at.tm_hour, at.tm_min);
  }
  snprintf(text, sizeof(text), "%s %s",
           staleShown ? "Sin actualizar desde" : "hoy, act.", when);
  theme::drawCentered(fb, body, y, text);
  y += line + 4;
  constexpr int16_t MARGIN = 6;
  const char *labels[ROWS] = {"Entrada", "Salida", "Caché lectura",
                              "Caché escritura", "7 días"};
  const uint64_t values[ROWS] = {t.input, t.output, t.cacheRead, t.cacheWrite,
                                 t.week};
  for (int16_t i = 0; i < ROWS; ++i, y += line) {
    fb.drawText(body.x + MARGIN, y, labels[i], theme::FONT, Color::Black);
    formatCount(text, sizeof(text), values[i]);
    const int16_t w = gfx::Framebuffer::textWidth(text, theme::FONT);
    fb.drawText(body.x + body.w - MARGIN - w, y, text, theme::FONT,
                Color::Black);
  }
}

// Medidor hoy/meta (verde → rojo, los 6 en rojo al llegar) solo con USB, meta
// y el medidor prendido; si no, apagados. Solo toca los LEDs al cambiar.
void updateTokenLeds(const usb_protocol::Tokens *t) {
  int16_t want = -1;
  if (meterOn && t != nullptr && t->goal > 0 &&
      power::state() == power::State::Usb) {
    const uint64_t today = tokensToday(*t);
    want = today >= t->goal
               ? LEDS_FULL
               : static_cast<int16_t>(static_cast<double>(today) * 255 /
                                      static_cast<double>(t->goal));
  }
  if (want == tokenLeds) {
    return;
  }
  tokenLeds = want;
  LOG_I(TAG, "medidor de tokens %d", want);
  if (want < 0) {
    led_fx::stop();
  } else if (want == LEDS_FULL) {
    led_fx::fill(RED);
  } else {
    led_fx::meter(want);
  }
}

#if BADGE_SDR
// Solo dice si se puede abrir: sin USB el receptor no enciende.
void drawSdr(gfx::Framebuffer &fb, const Area &body) {
  const bool usb = power::state() == power::State::Usb;
  shown = usb;
  const int16_t line = theme::FONT.lineHeight;
  const int16_t y = body.y + (body.h - 3 * line) / 2;
  theme::drawCentered(fb, body, y, "Receptor de I/Q 2.4 GHz");
  if (usb) {
    theme::drawCentered(fb, body, y + line, "Canal, tasa y ráfagas");
    theme::drawCentered(fb, body, y + 2 * line, "A: abrir");
  } else {
    theme::drawCentered(fb, body, y + line, "USB requerido");
    theme::drawCentered(fb, body, y + 2 * line, "Conecta el badge a la PC");
  }
}
#endif

void draw(gfx::Framebuffer &fb, const Area &area) {
  if (view == View::Frame && framed) {
    frame::draw(fb, area); // Pantalla completa, sin barras
    if (frameKeys) {
      const int16_t top = area.y + area.h - cfg::ui::BAR_HEIGHT;
      fb.fillRect(area.x, top, area.w, cfg::ui::BAR_HEIGHT, Color::White);
      theme::drawSoftkeys(fb, area, "Luz", "Salir");
    }
    return;
  }
  const uint8_t n = static_cast<uint8_t>(view);
  char title[32];
  snprintf(title, sizeof(title), "< %s %u/%u >", VIEW_TITLES[n], n + 1,
           static_cast<unsigned>(View::Count));
  Area body = theme::drawTitle(fb, area, title);
  const char *a = "Luz";
  if (view == View::Tokens) {
    a = "Medidor";
#if BADGE_SDR
  } else if (view == View::Sdr) {
    a = power::state() == power::State::Usb ? "Abrir" : nullptr;
#endif
  } else if (view == View::Timer) {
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
  case View::Tokens:
    drawTokens(fb, body);
    break;
#if BADGE_SDR
  case View::Sdr:
    drawSdr(fb, body);
    break;
#endif
  default: {
    const int16_t y = body.y + body.h / 2 - theme::FONT.lineHeight;
    theme::drawCentered(fb, body, y, "Sin imagen");
    theme::drawCentered(fb, body, y + theme::FONT.lineHeight,
                        "Sube una con el configurador");
    break;
  }
  }
}

bool onEvent(const Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
  if (frameKeys && view == View::Frame) {
    frameKeys = false; // El botón también hace lo suyo
    app_manager::invalidate();
  }
  if (timer == Timer::Done) { // Cualquier botón calla la alarma
    LOG_I(TAG, "alarma vista");
    if (id == Id::B) {
      return false; // "Salir" también sale (onExit la calla)
    }
    stopTimer();
    return true;
  }
  const uint8_t count = static_cast<uint8_t>(View::Count);
  switch (id) {
  case Id::Left:
  case Id::Right:
    setView(static_cast<View>(
        (static_cast<uint8_t>(view) + (id == Id::Left ? count - 1 : 1)) %
        count));
    return true;
  case Id::Up:
  case Id::Down:
    if (view == View::Frame) {
      showSlot(findSlot(slot, id == Id::Up ? -1 : 1));
    } else if (view == View::Tokens && usb_protocol::tokenPages() > 1) {
      const uint8_t pages = usb_protocol::tokenPages();
      page = (page + (id == Id::Up ? pages - 1 : 1)) % pages;
      LOG_I(TAG, "tokens página %u %s", page, usb_protocol::tokens(page).name);
      app_manager::invalidate(); // El medidor lo ajusta tick()
    } else if (view == View::Timer && timer == Timer::Idle) {
      timerMin = constrain(timerMin + (id == Id::Up ? 1 : -1), 1,
                           cfg::desk::TIMER_MAX_MIN);
      app_manager::invalidate();
    }
    return true;
  case Id::A:
#if BADGE_SDR
    if (view == View::Sdr) {
      if (power::state() == power::State::Usb) {
        app_manager::open("sdr"); // B regresa aquí, a la vista SDR
      }
      return true;
    }
#endif
    if (view == View::Tokens) {
      meterOn = !meterOn;
      LOG_I(TAG, "medidor %s", meterOn ? "prendido" : "apagado");
    } else if (view != View::Timer) {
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
  // Con USB, o con el temporizador en marcha, no regresa al gafete
  if (power::state() == power::State::Usb || timer == Timer::Running) {
    app_manager::holdOpen();
  }
  if (timer == Timer::Running) {
    const uint32_t left = timerLeftMs();
    if (left == 0) {
      timer = Timer::Done;
      LOG_I(TAG, "fin del temporizador");
      if (view != View::Timer) {
        setView(View::Timer); // "¡Tiempo!" y A = "OK", desde cualquier vista
      }
      led_fx::play(led_fx::Effect::Wave);
      app_manager::invalidate();
      return;
    }
    led_fx::meter(left * 255ull / (timerMin * 60000u));
  }
  if (view == View::Tokens) {
    const usb_protocol::Tokens *t = currentTokens();
    if (timer == Timer::Idle) {
      updateTokenLeds(t);
    }
    // Lo primero que llega se dibuja ya; después, como mucho cada
    // TOKENS_REDRAW_MS, y al pasar a "Sin actualizar".
    if (tokensStale(t) != staleShown ||
        (t != nullptr && t->changes != tokensShown &&
         (tokensShown == 0 ||
          millis() - tokensDrawnAt >= cfg::desk::TOKENS_REDRAW_MS))) {
      app_manager::invalidate();
    }
  }
#if BADGE_SDR
  if (view == View::Sdr && shown >= 0 &&
      (power::state() == power::State::Usb) != (shown == 1)) {
    app_manager::invalidate(); // "Abrir" o "USB requerido"
  }
#endif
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
