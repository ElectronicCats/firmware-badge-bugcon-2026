/**
 * @file card.cpp
 * @brief Vista y edición de mi estampa: teclado, catálogo y estadísticas.
 */
#include "card.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/buttons.h"
#include "../services/card.h"
#include "../ui/card_face.h"
#include "../ui/keyboard.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"

namespace card_app {
namespace {

using app_manager::Area;
using buttons::Id;
using gfx::Color;

bool isPress(const Event &event, Id id) {
  return event.type == EventType::ButtonPressed &&
         event.source == static_cast<uint8_t>(id);
}

bool isLongPress(const Event &event, Id id) {
  return event.type == EventType::ButtonLongPress &&
         event.source == static_cast<uint8_t>(id);
}

// Lo que no se puede hacer (letra de más, sin puntos) se dice en los LEDs.
void refuse() { led_fx::play(led_fx::Effect::Error); }

// Renglones del contenido que deben caber además de las teclas A/B al pie
// (el teclado y las estadísticas tienen 4).
constexpr int16_t CONTENT_ROWS = 4;

// Teclas A/B al pie solo si dejan lugar para el contenido (en el panel de
// 200×200, sí).
Area softkeys(gfx::Framebuffer &fb, const Area &body, const char *a,
              const char *b) {
  if (body.h - cfg::ui::BAR_HEIGHT < CONTENT_ROWS * theme::FONT.lineHeight) {
    return body;
  }
  return theme::drawSoftkeys(fb, body, a, b);
}

// Lista con desplazamiento: un renglón por opción, la elegida en negativo y
// "*" a la derecha de las marcadas. `top` es el primer renglón visible.
void drawList(gfx::Framebuffer &fb, const Area &body, size_t count,
              size_t selected, size_t &top, const char *(*label)(size_t),
              bool (*marked)(size_t)) {
  const gfx::Font &font = theme::FONT;
  const int16_t row = font.lineHeight;
  const size_t visible = max<int16_t>(body.h / row, 1);
  if (selected < top) {
    top = selected;
  } else if (selected >= top + visible) {
    top = selected - visible + 1;
  }
  for (size_t i = top; i < count && i < top + visible; ++i) {
    const int16_t y = body.y + (i - top) * row;
    Color ink = Color::Black;
    if (i == selected) {
      fb.fillRect(body.x, y, body.w, row, Color::Black);
      ink = Color::White;
    }
    fb.drawText(body.x + 2, y, label(i), font, ink);
    if (marked != nullptr && marked(i)) {
      const int16_t w = gfx::Framebuffer::textWidth("*", font);
      fb.drawText(body.x + body.w - w - 2, y, "*", font, ink);
    }
  }
}

// Arriba/abajo con vuelta; false si no era una flecha vertical.
bool moveInList(const Event &event, size_t count, size_t &selected) {
  if (!isPress(event, Id::Up) && !isPress(event, Id::Down)) {
    return false;
  }
  selected = (selected + (isPress(event, Id::Up) ? count - 1 : 1)) % count;
  app_manager::invalidate();
  return true;
}

extern const app_manager::App EDIT;
extern const app_manager::App PICKER;
extern const app_manager::App STATS;

// --- Vista -------------------------------------------------------------------
// Copia de avatar.bin. Leerlo tarda ≈ 9 ms (LittleFS), así que se lee al
// abrir la vista y cuando cambia mi estampa (CardChanged: p. ej. AVTR con la
// vista abierta), no en cada dibujo.
uint8_t avatarImage[cfg::card::AVATAR_BYTES];
bool avatarStale = true; // Hay que volver a leerlo
bool avatarLoaded = false;

void onCardChanged(const Event &, void *) { avatarStale = true; }

void onViewEnter() { avatarStale = true; }

void drawView(gfx::Framebuffer &fb, const Area &area) {
  const card::Card &mine = card::get();
  const char *team = card::teamName(mine.team);
  char title[40];
  if (mine.badgeNo != 0 && team != nullptr) {
    snprintf(title, sizeof(title), "#%u · %s", mine.badgeNo, team);
  } else if (mine.badgeNo != 0) {
    snprintf(title, sizeof(title), "Mi Estampa #%u", mine.badgeNo);
  } else {
    snprintf(title, sizeof(title), "%s", team != nullptr ? team : "Mi Estampa");
  }
  Area body = theme::drawTitle(fb, area, title);
  body = softkeys(fb, body, "Editar", "Atrás");
  if (avatarStale) {
    avatarLoaded =
        (mine.flags & card::FLAG_AVATAR) != 0 && card::avatar(avatarImage);
    avatarStale = false;
  }
  card_face::draw(fb, body, mine, avatarLoaded ? avatarImage : nullptr);
}

bool onViewEvent(const Event &event) {
  if (!isPress(event, Id::A)) {
    return false;
  }
  app_manager::push(EDIT);
  return true;
}

// --- Editar ------------------------------------------------------------------
enum Field : uint8_t {
  FIELD_NICK,
  FIELD_TEAM,
  FIELD_POSITION,
  FIELD_STATS,
  FIELD_PHONE
};
const char *const FIELDS[] = {"Nickname", "Villa", "Posición", "Estadísticas",
                              "Desde el teléfono"};
// Palabras completas en la pantalla de reparto, donde caben; el gafete y la
// estampa usan las siglas de card::statName() por el espacio.
const char *const STAT_LABELS[card::STAT_COUNT] = {"Ataque", "Defensa", "Hack",
                                                   "Suerte"};
constexpr size_t FIELD_COUNT = sizeof(FIELDS) / sizeof(FIELDS[0]);

// Se conserva al regresar, como en el menú.
size_t field = 0;
size_t fieldTop = 0;
bool pickingTeam = false; // Lo que edita PICKER

const char *fieldLabel(size_t i) { return FIELDS[i]; }

static_assert(keyboard::MAX_BYTES == card::NICK_BYTES, "el teclado mide 16 B");
char nick[card::NICK_BYTES + 1]; // Lo que tenía al abrir el teclado

const char *saveNickname(const char *text) {
  // Sin cambios no se escribe el flash; vacío (o solo espacios) se rechaza.
  if (strcmp(text, nick) == 0) {
    return nullptr;
  }
  switch (card::setNickname(text)) {
  case card::Edit::Ok:
    return nullptr;
  case card::Edit::Nickname:
    return "Escribe tu nickname";
  default:
    return "No se guardó. Presiona OK otra vez";
  }
}

void drawEdit(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Editar estampa");
  body = theme::drawSoftkeys(fb, body, "Elegir", "Atrás");
  drawList(fb, body, FIELD_COUNT, field, fieldTop, fieldLabel, nullptr);
}

bool onEditEvent(const Event &event) {
  if (moveInList(event, FIELD_COUNT, field)) {
    return true;
  }
  if (!isPress(event, Id::A)) {
    return false;
  }
  switch (field) {
  case FIELD_NICK:
    // "Jugador NNNN" no se edita: se reemplaza. Empezar vacío ahorra borrarlo.
    card::nickname(nick, sizeof(nick));
    keyboard::open(card::defaultNickname() ? "" : nick, saveNickname);
    break;
  case FIELD_TEAM:
  case FIELD_POSITION:
    pickingTeam = field == FIELD_TEAM;
    app_manager::push(PICKER);
    break;
  case FIELD_STATS:
    app_manager::push(STATS);
    break;
  default:
    app_manager::open("wifi"); // apps/wifi_setup
    break;
  }
  return true;
}

// --- Villa / Posición ----------------------------------------------------
// El catálogo y al final "Ninguna" (card::NONE).
size_t choice = 0;
size_t choiceTop = 0;

size_t catalogCount() {
  return pickingTeam ? card::teamCount() : card::positionCount();
}

uint8_t choiceValue(size_t i) {
  return i < catalogCount() ? static_cast<uint8_t>(i) : card::NONE;
}

uint8_t currentChoice() {
  return pickingTeam ? card::get().team : card::get().position;
}

const char *choiceLabel(size_t i) {
  const uint8_t value = choiceValue(i);
  const char *name =
      pickingTeam ? card::teamName(value) : card::positionName(value);
  return name != nullptr ? name : "Ninguna";
}

bool isCurrentChoice(size_t i) { return choiceValue(i) == currentChoice(); }

void onPickerEnter() {
  const uint8_t current = currentChoice();
  choice = current < catalogCount() ? current : catalogCount();
  choiceTop = 0;
}

void drawPicker(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, pickingTeam ? "Villa" : "Posición");
  body = theme::drawSoftkeys(fb, body, "Guardar", "Atrás");
  drawList(fb, body, catalogCount() + 1, choice, choiceTop, choiceLabel,
           isCurrentChoice);
}

bool onPickerEvent(const Event &event) {
  if (moveInList(event, catalogCount() + 1, choice)) {
    return true;
  }
  if (!isPress(event, Id::A)) {
    return false;
  }
  const uint8_t value = choiceValue(choice);
  if (value != currentChoice() &&
      !(pickingTeam ? card::setTeam(value) : card::setPosition(value))) {
    refuse();
    return true;
  }
  app_manager::pop();
  return true;
}

// --- Estadísticas ------------------------------------------------------------
// Se editan en una copia; A la guarda con setFields() (valida el presupuesto,
// firma y guarda) y B la descarta.
uint8_t draft[card::STAT_COUNT];
uint8_t stat = 0;
uint8_t pressedValue = 0; // draft[stat] al presionar izquierda/derecha

uint16_t freePoints() {
  uint16_t used = 0;
  for (uint8_t value : draft) {
    used += value;
  }
  return used < cfg::card::STAT_BUDGET ? cfg::card::STAT_BUDGET - used : 0;
}

void onStatsEnter() {
  memcpy(draft, card::get().stats, sizeof(draft));
  stat = 0;
}

void drawStats(gfx::Framebuffer &fb, const Area &area) {
  char title[24];
  snprintf(title, sizeof(title), "Puntos libres: %u", freePoints());
  Area body = theme::drawTitle(fb, area, title);
  body = softkeys(fb, body, "Guardar", "Cancelar"); // B descarta el reparto

  const gfx::Font &font = theme::FONT;
  const int16_t line = font.lineHeight;
  const int16_t rowH =
      constrain(static_cast<int16_t>(body.h / card::STAT_COUNT), line,
                static_cast<int16_t>(2 * line));
  const int16_t labelW = gfx::Framebuffer::textWidth("Defensa ", font);
  const int16_t valueW = gfx::Framebuffer::textWidth(" 99", font);
  const int16_t barX = body.x + 2 + labelW;
  const int16_t barW = body.w - 4 - labelW - valueW;
  const int16_t top = body.y + (body.h - rowH * card::STAT_COUNT) / 2;
  for (uint8_t s = 0; s < card::STAT_COUNT; ++s) {
    const int16_t y = top + s * rowH;
    const int16_t textY = y + (rowH - line) / 2;
    Color ink = Color::Black;
    if (s == stat) {
      fb.fillRect(body.x, y, body.w, rowH, Color::Black);
      ink = Color::White;
    }
    fb.drawText(body.x + 2, textY, STAT_LABELS[s], font, ink);
    char value[4];
    snprintf(value, sizeof(value), "%u", draft[s]);
    fb.drawText(body.x + body.w - 2 - gfx::Framebuffer::textWidth(value, font),
                textY, value, font, ink);
    // Barra de 0 a STAT_MAX, del alto de las mayúsculas.
    const int16_t barH = max<int16_t>(font.ascent - 4, 3);
    const int16_t barY = textY + font.ascent - barH;
    fb.drawRect(barX, barY, barW, barH, ink);
    fb.fillRect(barX, barY, barW * draft[s] / cfg::card::STAT_MAX, barH, ink);
  }
}

// Lleva la estadística elegida a `target`, sin pasar de STAT_MAX ni de los
// puntos libres; si no cambia nada (tope o sin puntos), lo dicen los LEDs.
void setStat(int target) {
  const int limit = min<int>(cfg::card::STAT_MAX, draft[stat] + freePoints());
  const uint8_t value = constrain(target, 0, limit);
  if (value == draft[stat]) {
    refuse();
    return;
  }
  draft[stat] = value;
  app_manager::invalidate();
}

void saveStats() {
  if (memcmp(draft, card::get().stats, sizeof(draft)) == 0) {
    app_manager::pop(); // Sin cambios: no se escribe el flash
    return;
  }
  card::Card next = card::get();
  memcpy(next.stats, draft, sizeof(draft));
  if (card::setFields(&next) != card::Edit::Ok) {
    refuse();
    return;
  }
  app_manager::pop();
}

constexpr int LONG_STEP = 10;

// Izquierda/derecha -/+1; sostenidas, -/+LONG_STEP desde donde se presionaron
// (como pasar una página en el álbum).
bool onStatsEvent(const Event &event) {
  const bool left = isPress(event, Id::Left);
  const bool longLeft = isLongPress(event, Id::Left);
  if (isPress(event, Id::Up) || isPress(event, Id::Down)) {
    const uint8_t step = isPress(event, Id::Up) ? card::STAT_COUNT - 1 : 1;
    stat = (stat + step) % card::STAT_COUNT;
    app_manager::invalidate();
  } else if (left || isPress(event, Id::Right)) {
    pressedValue = draft[stat];
    setStat(pressedValue + (left ? -1 : 1));
  } else if (longLeft || isLongPress(event, Id::Right)) {
    setStat(pressedValue + (longLeft ? -LONG_STEP : LONG_STEP));
  } else if (isPress(event, Id::A)) {
    saveStats();
  } else {
    return false;
  }
  return true;
}

const app_manager::App EDIT = {"cardedit",  false,    nullptr, nullptr,
                               onEditEvent, drawEdit, nullptr};
const app_manager::App PICKER = {"cardpick", false,         onPickerEnter,
                                 nullptr,    onPickerEvent, drawPicker,
                                 nullptr};
const app_manager::App STATS = {"cardstat",   false,     onStatsEnter, nullptr,
                                onStatsEvent, drawStats, nullptr};

// --- Invitación y recordatorio ----------------------------------------------
// La estampa tal como la verán los demás; A abre Editar con la vista debajo
// (B regresa a ver el nickname nuevo).
void drawOffer(gfx::Framebuffer &fb, const Area &area, const char *title,
               const char *yes, const char *no) {
  Area body = theme::drawTitle(fb, area, title);
  body = theme::drawSoftkeys(fb, body, yes, no);
  theme::drawCentered(fb, body, body.y + 1, "Así la verán los demás:");
  const int16_t skip = theme::FONT.lineHeight + 2;
  card_face::draw(fb,
                  {body.x, static_cast<int16_t>(body.y + skip), body.w,
                   static_cast<int16_t>(body.h - skip)},
                  card::get());
}

void openEdit() {
  app_manager::pop();
  app_manager::push(APP);
  app_manager::push(EDIT);
}

// Invitación: encima de Luces, tras el aviso de Debut. B regresa a Luces.
void drawInvite(gfx::Framebuffer &fb, const Area &area) {
  drawOffer(fb, area, "¿Personalizas tu estampa?", "Sí", "Después");
}

bool onInviteEvent(const Event &event) {
  if (!isPress(event, Id::A)) {
    return false; // B: Después
  }
  openEdit();
  return true;
}

const app_manager::App INVITE = {"invite",      false,      nullptr, nullptr,
                                 onInviteEvent, drawInvite, nullptr};

// Recordatorio: en lugar del intercambio; B ("Seguir") lo abre.
const app_manager::App *exchangeApp = nullptr;
// Una vez por encendido: sobrevive al deep sleep, no a apagar con SW1.
RTC_DATA_ATTR bool reminded = false;
// B se presionó aquí, no es el del A+B del gafete que sigue sostenido.
bool remindB = false;

void drawRemind(gfx::Framebuffer &fb, const Area &area) {
  drawOffer(fb, area, "¿Ponerle tu nombre?", "Editar", "Seguir");
}

// B sigue al soltarlo: sostenido regresa al gafete, como en todas partes. Las
// pulsaciones largas de A y B del A+B que abrió el aviso no lo cierran.
bool onRemindEvent(const Event &event) {
  const bool isB = event.source == static_cast<uint8_t>(Id::B);
  if (isPress(event, Id::A)) {
    openEdit();
  } else if (isPress(event, Id::B)) {
    remindB = true;
  } else if (event.type == EventType::ButtonReleased && isB && remindB) {
    remindB = false;
    app_manager::pop();
    app_manager::push(*exchangeApp);
  } else if (event.type == EventType::ButtonLongPress) {
    if (isB && remindB) {
      remindB = false;
      app_manager::popToRoot();
    }
  } else {
    return false;
  }
  return true;
}

const app_manager::App REMIND = {"remind",      false,      nullptr, nullptr,
                                 onRemindEvent, drawRemind, nullptr};

} // namespace

const app_manager::App APP = {"card",      false,    onViewEnter, nullptr,
                              onViewEvent, drawView, nullptr};

void invite() {
  if (card::defaultNickname()) {
    app_manager::notify(INVITE); // Tras los avisos que esperan
  }
}

bool exchange(const app_manager::App &app) {
  if (reminded || !card::defaultNickname()) {
    return app_manager::push(app);
  }
  reminded = true;
  exchangeApp = &app;
  remindB = false;
  return app_manager::push(REMIND);
}

bool init() {
  return event_bus::subscribe(EventType::CardChanged, onCardChanged);
}

} // namespace card_app
