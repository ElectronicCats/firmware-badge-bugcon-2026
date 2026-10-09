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

// Teclas A/B al pie solo si dejan lugar para el contenido: en la OLED no
// caben; en el panel de D-03, sí.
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
extern const app_manager::App KEYBOARD;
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
const char *const FIELDS[] = {"Nickname", "Selección", "Posición",
                              "Estadísticas", "Desde el teléfono"};
constexpr size_t FIELD_COUNT = sizeof(FIELDS) / sizeof(FIELDS[0]);

// Se conserva al regresar, como en el menú.
size_t field = 0;
size_t fieldTop = 0;
bool pickingTeam = false; // Lo que edita PICKER

const char *fieldLabel(size_t i) { return FIELDS[i]; }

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
    app_manager::push(KEYBOARD);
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
    app_manager::open("wifi"); // apps/wifi_setup (F6.13)
    break;
  }
  return true;
}

// --- Teclado (nickname) ------------------------------------------------------
// Tres renglones de 10 caracteres (Latin-1, lo que cubren las fuentes) y uno
// de acciones de dos columnas cada una.
constexpr int16_t KEY_COLS = 10;
constexpr int16_t CHAR_ROWS = 3;
constexpr int16_t KEY_ROWS = CHAR_ROWS + 1;
const char *const LETTERS[CHAR_ROWS] = {"abcdefghij", "klmnñopqrs",
                                        "tuvwxyz.-_"};
const char *const SYMBOLS[CHAR_ROWS] = {"1234567890", "áéíóúü¿?¡!",
                                        "@#$%&*+=()"};
enum Action : uint8_t { SHIFT, PAGE, SPACE, ERASE, DONE, ACTION_COUNT };
constexpr int16_t ACTION_SPAN = KEY_COLS / ACTION_COUNT;
static_assert(ACTION_SPAN * ACTION_COUNT == KEY_COLS,
              "las acciones llenan el renglón");

char text[card::NICK_BYTES + 1];
bool upper = false;   // Mayúsculas
bool symbols = false; // Página de cifras y signos
int16_t keyRow = 0;
int16_t keyCol = 0; // En el renglón de acciones, la acción es keyCol / SPAN

// Punto de código del carácter `col` de un renglón (UTF-8 de 1 o 2 bytes).
uint16_t charAt(const char *row, int16_t col) {
  const auto *s = reinterpret_cast<const uint8_t *>(row);
  uint16_t cp = 0;
  for (int16_t i = 0; i <= col; ++i) {
    if (s[0] < 0x80) {
      cp = *s++;
    } else {
      cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
      s += 2;
    }
  }
  return cp;
}

uint16_t keyChar(int16_t row, int16_t col) {
  uint16_t cp = charAt((symbols ? SYMBOLS : LETTERS)[row], col);
  // En Latin-1 las mayúsculas de a-z y de à-þ (menos ÷) están 0x20 abajo.
  if (upper &&
      ((cp >= 'a' && cp <= 'z') || (cp >= 0xE0 && cp <= 0xFE && cp != 0xF7))) {
    cp -= 0x20;
  }
  return cp;
}

// Escribe `cp` en UTF-8 (terminado en NUL); devuelve los bytes sin el NUL.
size_t encode(uint16_t cp, char *out) {
  if (cp < 0x80) {
    out[0] = static_cast<char>(cp);
    out[1] = '\0';
    return 1;
  }
  out[0] = static_cast<char>(0xC0 | (cp >> 6));
  out[1] = static_cast<char>(0x80 | (cp & 0x3F));
  out[2] = '\0';
  return 2;
}

void onKeyboardEnter() {
  card::nickname(text, sizeof(text));
  upper = false;
  symbols = false;
  keyRow = 0;
  keyCol = 0;
}

const char *actionLabel(uint8_t action) {
  switch (action) {
  case SHIFT:
    return "Aa";
  case PAGE:
    return symbols ? "abc" : "123";
  case ERASE:
    return "«";
  case DONE:
    return "OK";
  default:
    return ""; // SPACE se dibuja como ⎵ (no está en Latin-1)
  }
}

void drawKey(gfx::Framebuffer &fb, const Area &cell, const char *label,
             bool selected, bool space) {
  Color ink = Color::Black;
  if (selected) {
    fb.fillRect(cell.x, cell.y, cell.w, cell.h, Color::Black);
    ink = Color::White;
  }
  const gfx::Font &font = theme::FONT;
  if (space) {
    const int16_t w = min<int16_t>(cell.w - 6, 3 * 6);
    const int16_t x = cell.x + (cell.w - w) / 2;
    const int16_t base = cell.y + (cell.h + font.ascent) / 2;
    fb.drawHLine(x, base, w, ink);
    fb.drawVLine(x, base - 3, 3, ink);
    fb.drawVLine(x + w - 1, base - 3, 3, ink);
    return;
  }
  theme::drawCentered(fb, cell, cell.y + (cell.h - font.lineHeight) / 2, label,
                      ink, font);
}

// El texto va en el título con "_" de cursor: así cabe el teclado en la OLED.
void drawKeyboard(gfx::Framebuffer &fb, const Area &area) {
  char title[card::NICK_BYTES + 2];
  snprintf(title, sizeof(title), "%s_", text);
  Area body = theme::drawTitle(fb, area, title);
  body = softkeys(fb, body, "Escribir", "Cancelar");

  const int16_t line = theme::FONT.lineHeight;
  const int16_t unit = body.w / KEY_COLS;
  const int16_t rowH = constrain(static_cast<int16_t>(body.h / KEY_ROWS), line,
                                 static_cast<int16_t>(2 * line));
  const int16_t left = body.x + (body.w - unit * KEY_COLS) / 2;
  const int16_t top = body.y + (body.h - rowH * KEY_ROWS) / 2;
  char label[3];
  for (int16_t r = 0; r < CHAR_ROWS; ++r) {
    for (int16_t c = 0; c < KEY_COLS; ++c) {
      encode(keyChar(r, c), label);
      drawKey(fb,
              {static_cast<int16_t>(left + c * unit),
               static_cast<int16_t>(top + r * rowH), unit, rowH},
              label, r == keyRow && c == keyCol, false);
    }
  }
  const int16_t y = top + CHAR_ROWS * rowH;
  for (uint8_t a = 0; a < ACTION_COUNT; ++a) {
    drawKey(fb,
            {static_cast<int16_t>(left + a * ACTION_SPAN * unit), y,
             static_cast<int16_t>(ACTION_SPAN * unit), rowH},
            actionLabel(a), keyRow == CHAR_ROWS && keyCol / ACTION_SPAN == a,
            a == SPACE);
  }
}

void append(uint16_t cp) {
  char bytes[3];
  const size_t n = encode(cp, bytes);
  const size_t length = strlen(text);
  if (length + n > card::NICK_BYTES) {
    refuse(); // No cabe en los 16 B de la estampa
    return;
  }
  memcpy(text + length, bytes, n + 1);
}

// Quita el último carácter sin partir uno de 2 bytes.
void erase() {
  size_t length = strlen(text);
  while (length > 0 && (static_cast<uint8_t>(text[--length]) & 0xC0) == 0x80) {
  }
  text[length] = '\0';
}

void done() {
  char current[card::NICK_BYTES + 1];
  card::nickname(current, sizeof(current));
  if (strcmp(text, current) == 0) {
    app_manager::pop(); // Sin cambios: no se escribe el flash
    return;
  }
  if (card::setNickname(text) != card::Edit::Ok) {
    refuse(); // Vacío (o solo espacios) o no se pudo guardar
    return;
  }
  app_manager::pop();
}

void press() {
  if (keyRow < CHAR_ROWS) {
    append(keyChar(keyRow, keyCol));
    return;
  }
  switch (keyCol / ACTION_SPAN) {
  case SHIFT:
    upper = !upper;
    break;
  case PAGE:
    symbols = !symbols;
    break;
  case SPACE:
    append(' ');
    break;
  case ERASE:
    erase();
    break;
  default:
    done();
    return;
  }
}

bool onKeyboardEvent(const Event &event) {
  const bool actions = keyRow == CHAR_ROWS;
  if (isPress(event, Id::Left) || isPress(event, Id::Right)) {
    const int16_t step = isPress(event, Id::Left) ? -1 : 1;
    if (actions) {
      const int16_t action = keyCol / ACTION_SPAN;
      keyCol = (action + ACTION_COUNT + step) % ACTION_COUNT * ACTION_SPAN;
    } else {
      keyCol = (keyCol + KEY_COLS + step) % KEY_COLS;
    }
  } else if (isPress(event, Id::Up) || isPress(event, Id::Down)) {
    const int16_t step = isPress(event, Id::Up) ? -1 : 1;
    keyRow = (keyRow + KEY_ROWS + step) % KEY_ROWS;
  } else if (isPress(event, Id::A)) {
    press();
  } else if (isLongPress(event, Id::A) && actions &&
             keyCol / ACTION_SPAN == ERASE) {
    text[0] = '\0'; // Sostener «: borra todo
  } else {
    return false; // B: cancelar
  }
  app_manager::invalidate();
  return true;
}

// --- Selección / Posición ----------------------------------------------------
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
  Area body =
      theme::drawTitle(fb, area, pickingTeam ? "Selección" : "Posición");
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
  body = softkeys(fb, body, "Guardar", "Atrás");

  const gfx::Font &font = theme::FONT;
  const int16_t line = font.lineHeight;
  const int16_t rowH =
      constrain(static_cast<int16_t>(body.h / card::STAT_COUNT), line,
                static_cast<int16_t>(2 * line));
  const int16_t labelW = gfx::Framebuffer::textWidth("ATK ", font);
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
    fb.drawText(body.x + 2, textY, card::statName(s), font, ink);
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
const app_manager::App KEYBOARD = {"cardnick", false,           onKeyboardEnter,
                                   nullptr,    onKeyboardEvent, drawKeyboard,
                                   nullptr};
const app_manager::App PICKER = {"cardpick", false,         onPickerEnter,
                                 nullptr,    onPickerEvent, drawPicker,
                                 nullptr};
const app_manager::App STATS = {"cardstat",   false,     onStatsEnter, nullptr,
                                onStatsEvent, drawStats, nullptr};

} // namespace

const app_manager::App APP = {"card",      false,    onViewEnter, nullptr,
                              onViewEvent, drawView, nullptr};

bool init() {
  return event_bus::subscribe(EventType::CardChanged, onCardChanged);
}

} // namespace card_app
