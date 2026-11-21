/**
 * @file settings.cpp
 * @brief Pantallas de Ajustes y la confirmación de los borrados.
 */
#include "settings.h"

#include <Arduino.h>

#include "../services/album.h"
#include "../services/battery.h"
#include "../services/card.h"
#include "../services/challenge_engine.h"
#include "../services/champion.h"
#include "../services/ir_remote.h"
#include "../services/slots.h"
#include "../services/storage.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"
#include "cup.h"
#include "futbolito.h"
#include "laberinto.h"
#include "penalty.h"
#include "tvgone.h"

namespace settings {
namespace {

constexpr const char *TAG = "ajustes";
constexpr const char *FILE_NAME = "settings.bin"; // Brillo elegido (1 byte)
constexpr uint16_t FORMAT = 1;

using app_manager::Area;
using buttons::Id;
using gfx::Color;

enum Option : uint8_t {
  BATTERY,
  BRIGHTNESS,
  HOME_SCREEN,
  HOWTO,
  PROGRESS,
  DATA,
  OPTION_COUNT
};

struct Choice {
  const char *label;
  const char *question;
  const char *lines; // Lo que se borra, un renglón por '\n'
  const char *done;
};

const Choice CHOICES[OPTION_COUNT] = {
    // Sin borrado: la pantalla es la de CONFIRM_BATTERY, no la de CONFIRM.
    {"Pilas nuevas", "¿Pilas nuevas?", "El indicador de pilas\nvuelve a lleno.",
     "Indicador de pilas en lleno"},
    {"Brillo de LEDs", nullptr, nullptr, nullptr},     // Pantalla BRIGHT
    {"Pantalla de inicio", nullptr, nullptr, nullptr}, // Pantalla HOME_PICK
    {"Cómo usar", nullptr, nullptr, nullptr},          // Pantalla HOW
    {"Borrar progreso", "¿Borrar progreso?",
     "Se borran:\n- Récords de los juegos\n- Estampas del álbum\n- Tiros "
     "de los retos",
     "Progreso borrado"},
    {"Borrar datos", "¿Borrar datos?",
     "Se borran:\n- Récords de los juegos\n- Estampas del álbum\n- Tiros "
     "de los retos\n- Tu estampa y nickname\n- Imágenes de los slots\nEl "
     "badge queda de fábrica.",
     "Datos borrados"},
};

size_t selected = 0;
size_t top = 0;
const char *notice = nullptr; // Resultado del último borrado
bool armed = false;           // A se presionó ya en la confirmación

bool isPress(const Event &event, Id id) {
  return event.type == EventType::ButtonPressed &&
         event.source == static_cast<uint8_t>(id);
}

bool isLongPress(const Event &event, Id id) {
  return event.type == EventType::ButtonLongPress &&
         event.source == static_cast<uint8_t>(id);
}

// Progreso primero: card::reset() re-firma las especiales que queden.
bool erase(size_t option) {
  bool ok = penalty_app::clearRecords();
  ok = album::clear() && ok;
  ok = challenge_engine::clearShares() && ok;
  ok = champion::clear() && ok;
  ok = laberinto_app::resetProgress() && ok;
  if (option == DATA) {
    ok = cup_app::resetTutorial() && ok;
    ok = futbolito_app::resetTutorial() && ok;
    ok = tvgone::reset() && ok;
    ok = ir_remote::reset() && ok;
    ok = card::reset() && ok;
    ok = (!storage::exists(FILE_NAME) || storage::remove(FILE_NAME)) && ok;
    for (uint8_t n = 0; n < cfg::slots::COUNT; ++n) {
      ok = slots::remove(n) && ok;
    }
    ok = slots::setHome(slots::NONE) && ok;
    led_fx::setBrightness(cfg::leds::DEFAULT_BRIGHTNESS);
  }
  LOG_I(TAG, "%s: %s", CHOICES[option].label, ok ? "ok" : "falló");
  return ok;
}

// --- Confirmación ------------------------------------------------------------
void onConfirmEnter() {
  armed = false;
  led_fx::play(led_fx::Effect::Error);
}

void onConfirmExit() { led_fx::stop(); }

// Los parpadeos rojos se repiten mientras la pregunta está en pantalla.
void confirmTick() {
  if (led_fx::current() == led_fx::Effect::None) {
    led_fx::play(led_fx::Effect::Error);
  }
}

void drawConfirm(gfx::Framebuffer &fb, const Area &area) {
  const Choice &c = CHOICES[selected];
  Area body = theme::drawTitle(fb, area, c.question);
  // Un toque no borra: la tecla dice que hay que sostenerla.
  body = theme::drawSoftkeys(fb, body, "Mantén: borrar", "Cancelar");
  const int16_t row = theme::FONT.lineHeight;
  fb.drawText(body.x + 2, body.y + row / 2, c.lines, theme::FONT, Color::Black);
  theme::drawFooter(fb, body, "No se puede deshacer.", "Mantén A para borrar");
}

// A sostenida desde la lista no cuenta: hay que soltarla y volver a
// presionarla aquí. B (sin atender) cancela.
bool onConfirmEvent(const Event &event) {
  if (isPress(event, Id::A)) {
    armed = true;
    return true;
  }
  if (!isLongPress(event, Id::A)) {
    return false;
  }
  if (armed) {
    const bool ok = erase(selected);
    app_manager::pop();
    notice = ok ? CHOICES[selected].done : "No se pudo borrar";
    if (!ok) {
      led_fx::play(led_fx::Effect::Error);
    }
    app_manager::invalidate();
  }
  return true;
}

const app_manager::App CONFIRM = {"confirmar",   true,           onConfirmEnter,
                                  onConfirmExit, onConfirmEvent, drawConfirm,
                                  confirmTick};

// --- Pilas nuevas: no borra nada, así que un toque en A basta
// -----------------
void drawBattery(gfx::Framebuffer &fb, const Area &area) {
  const Choice &c = CHOICES[BATTERY];
  Area body = theme::drawTitle(fb, area, c.question);
  body = theme::drawSoftkeys(fb, body, "Sí", "No");
  const int16_t row = theme::FONT.lineHeight;
  fb.drawText(body.x + 2, body.y + row / 2, c.lines, theme::FONT, Color::Black);
  theme::drawFooter(fb, body, "Úsalo al cambiar las pilas.", nullptr);
}

bool onBatteryEvent(const Event &event) {
  if (!isPress(event, Id::A)) {
    return false; // B cancela
  }
  const bool ok = battery::reset();
  app_manager::pop();
  notice = ok ? CHOICES[BATTERY].done : "No se pudo guardar";
  app_manager::invalidate();
  return true;
}

const app_manager::App CONFIRM_BATTERY = {
    "pilas", true, nullptr, nullptr, onBatteryEvent, drawBattery, nullptr};

// --- Brillo de LEDs: Izq/Der cambian y los 6 LEDs muestran el nivel
// ------------
constexpr uint8_t LEVELS[] = {8, 16, cfg::leds::DEFAULT_BRIGHTNESS, 48,
                              cfg::leds::MAX_BRIGHTNESS};
constexpr size_t LEVEL_COUNT = sizeof(LEVELS);
uint8_t levelAtEnter = 0;

size_t levelIndex() {
  size_t best = 0;
  for (size_t i = 1; i < LEVEL_COUNT; ++i) {
    if (abs(LEVELS[i] - led_fx::brightness()) <
        abs(LEVELS[best] - led_fx::brightness())) {
      best = i;
    }
  }
  return best;
}

void onBrightEnter() {
  levelAtEnter = led_fx::brightness();
  led_fx::fill({255, 255, 255});
}

void onBrightExit() {
  led_fx::stop();
  const uint8_t level = led_fx::brightness();
  if (level != levelAtEnter) {
    storage::save(FILE_NAME, FORMAT, &level, sizeof(level));
  }
}

void drawBright(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Brillo de LEDs");
  body = theme::drawSoftkeys(fb, body, nullptr, "Listo");
  body = theme::drawFooter(fb, body, nullptr, "Izq / Der: cambiar");
  constexpr int16_t BOX = 20;
  constexpr int16_t GAP = 8;
  const int16_t left =
      body.x + (body.w - (LEVEL_COUNT * BOX + (LEVEL_COUNT - 1) * GAP)) / 2;
  const int16_t top = body.y + (body.h - BOX) / 2;
  for (size_t i = 0; i < LEVEL_COUNT; ++i) {
    const int16_t x = left + i * (BOX + GAP);
    if (i <= levelIndex()) {
      fb.fillRect(x, top, BOX, BOX, Color::Black);
    } else {
      fb.drawRect(x, top, BOX, BOX, Color::Black);
    }
  }
}

bool onBrightEvent(const Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const size_t now = levelIndex();
  if (event.source == static_cast<uint8_t>(Id::Left) && now > 0) {
    led_fx::setBrightness(LEVELS[now - 1]);
  } else if (event.source == static_cast<uint8_t>(Id::Right) &&
             now + 1 < LEVEL_COUNT) {
    led_fx::setBrightness(LEVELS[now + 1]);
  } else {
    return false; // B sale
  }
  app_manager::invalidate();
  return true;
}

const app_manager::App BRIGHT = {"brillo",     true,          onBrightEnter,
                                 onBrightExit, onBrightEvent, drawBright,
                                 nullptr};

// --- Pantalla de inicio: el gafete o una de las imágenes subidas
// -------------- entry[0] = la plantilla (el gafete); las demás, los slots
// llenos (los mismos nombres que el pie del gafete y el configurador).
uint8_t entry[1 + cfg::slots::COUNT];
size_t entryCount = 0;
size_t entrySelected = 0;
size_t entryTop = 0;
char entryLabel[16];

void onHomePickEnter() {
  entryCount = 0;
  entry[entryCount++] = slots::NONE;
  for (uint8_t n = 0; n < cfg::slots::COUNT; ++n) {
    if (slots::exists(n)) {
      entry[entryCount++] = n;
    }
  }
  entrySelected = 0;
  for (size_t i = 1; i < entryCount; ++i) {
    if (entry[i] == slots::home()) {
      entrySelected = i;
    }
  }
}

const char *homePickLabel(size_t i, char *right) {
  if (entry[i] == slots::home()) {
    snprintf(right, theme::LIST_RIGHT, "activa");
  }
  if (entry[i] == slots::NONE) {
    return "Plantilla";
  }
  snprintf(entryLabel, sizeof(entryLabel), "Slot %u", entry[i]);
  return entryLabel;
}

void drawHomePick(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Pantalla de inicio");
  body = theme::drawSoftkeys(fb, body, "Elegir", "Atrás");
  theme::drawList(fb, body, entryCount, entrySelected, entryTop, homePickLabel);
}

bool onHomePickEvent(const Event &event) {
  if (isPress(event, Id::A)) {
    const bool ok = slots::setHome(entry[entrySelected]);
    app_manager::pop();
    notice = !ok                                   ? "No se pudo guardar"
             : entry[entrySelected] == slots::NONE ? "Inicio: la plantilla"
                                                   : "Inicio: la imagen";
    app_manager::invalidate();
    return true;
  }
  return theme::listEvent(event, entryCount, entrySelected); // B sale
}

const app_manager::App HOME_PICK = {
    "inicio",        true,         onHomePickEnter, nullptr,
    onHomePickEvent, drawHomePick, nullptr};

// --- Cómo usar: tres pantallas, A pasa a la siguiente
// --------------------------
struct Page {
  const char *title;
  const char *lines;
};

const Page PAGES[] = {
    {"Cómo usar 1/3",
     "En el gafete, A abre el menú.\nFlechas: elegir.\nA: entrar. B: "
     "atrás.\nSostén B: volver al gafete."},
    {"Cómo usar 2/3",
     "Infrarrojo: Enviar mi estampa\no Recibir.\nJunta las puntas de arriba\n"
     "de los dos badges y no los\nmuevas."},
    {"Cómo usar 3/3",
     "Para apagar, mueve SW1.\nLa pantalla conserva tu\ngafete sin energía.\n"
     "Sin tocarlo, el badge duerme\ny un botón lo despierta."},
};
constexpr size_t PAGE_COUNT = sizeof(PAGES) / sizeof(PAGES[0]);
size_t page = 0;

void onHowEnter() { page = 0; }

void drawHow(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, PAGES[page].title);
  body = theme::drawSoftkeys(
      fb, body, page + 1 < PAGE_COUNT ? "Siguiente" : "Listo", "Atrás");
  fb.drawText(body.x + 2, body.y + theme::FONT.lineHeight / 2,
              PAGES[page].lines, theme::FONT, Color::Black);
}

bool onHowEvent(const Event &event) {
  if (!isPress(event, Id::A)) {
    return false; // B sale
  }
  if (++page < PAGE_COUNT) {
    app_manager::invalidate();
  } else {
    app_manager::pop();
  }
  return true;
}

const app_manager::App HOW = {"como",     true,    onHowEnter, nullptr,
                              onHowEvent, drawHow, nullptr};

// --- Lista -------------------------------------------------------------------
void onEnter() { notice = nullptr; }

const char *label(size_t i, char *) { return CHOICES[i].label; }

void draw(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Ajustes");
  body = theme::drawSoftkeys(fb, body, "Elegir", "Atrás");
  body = theme::drawFooter(fb, body, notice, nullptr);
  theme::drawList(fb, body, OPTION_COUNT, selected, top, label);
}

bool onEvent(const Event &event) {
  if (notice != nullptr && event.type == EventType::ButtonPressed) {
    notice = nullptr; // El resultado dura hasta la siguiente tecla
    app_manager::invalidate();
  }
  if (isPress(event, Id::A)) {
    app_manager::push(selected == BATTERY       ? CONFIRM_BATTERY
                      : selected == BRIGHTNESS  ? BRIGHT
                      : selected == HOME_SCREEN ? HOME_PICK
                      : selected == HOWTO       ? HOW
                                                : CONFIRM);
  } else if (!theme::listEvent(event, OPTION_COUNT, selected)) {
    return false;
  }
  return true;
}

} // namespace

const app_manager::App APP = {"settings", true, onEnter, nullptr,
                              onEvent,    draw, nullptr};

bool init() {
  uint16_t version = 0;
  uint8_t level = 0;
  if (storage::load(FILE_NAME, version, &level, sizeof(level)) ==
          static_cast<int32_t>(sizeof(level)) &&
      version == FORMAT) {
    led_fx::setBrightness(level);
  }
  return true; // Sin archivo: el brillo de fábrica
}

} // namespace settings
