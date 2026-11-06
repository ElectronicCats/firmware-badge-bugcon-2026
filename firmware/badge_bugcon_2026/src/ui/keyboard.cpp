/**
 * @file keyboard.cpp
 * @brief Teclado en pantalla con el D-pad (el del nickname de Mi Estampa).
 */
#include "keyboard.h"

#include <Arduino.h>
#include <string.h>

#include "../peripherals/buttons.h"
#include "led_fx.h"
#include "theme.h"

namespace keyboard {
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

const char *error = nullptr; // Encima de las teclas hasta el siguiente botón

// Lo que no se puede hacer (letra de más, texto rechazado): LEDs y el motivo.
void refuse(const char *why) {
  error = why;
  led_fx::play(led_fx::Effect::Error);
}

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

char text[MAX_BYTES + 1];
const char *(*saveText)(const char *) = nullptr;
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

void onEnter() {
  error = nullptr;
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

// Lo que hará A con la tecla elegida: "Guardar" sobre OK es la pista de cómo
// terminar.
const char *softkeyA() {
  if (keyRow < CHAR_ROWS) {
    return "Escribir";
  }
  switch (keyCol / ACTION_SPAN) {
  case SHIFT:
  case PAGE:
    return "Cambiar";
  case SPACE:
    return "Espacio";
  case ERASE:
    return "Borrar";
  default:
    return "Guardar";
  }
}

// El texto va en el título con "_" de cursor: así queda más lugar para el
// teclado.
void draw(gfx::Framebuffer &fb, const Area &area) {
  char title[MAX_BYTES + 2];
  snprintf(title, sizeof(title), "%s_", text);
  Area body = theme::drawTitle(fb, area, title);
  body = theme::drawSoftkeys(fb, body, softkeyA(), "Cancelar");

  const int16_t line = theme::FONT.lineHeight;
  const int16_t unit = body.w / KEY_COLS;
  const int16_t rowH = constrain(static_cast<int16_t>(body.h / KEY_ROWS), line,
                                 static_cast<int16_t>(2 * line));
  const int16_t left = body.x + (body.w - unit * KEY_COLS) / 2;
  const int16_t top = body.y + (body.h - rowH * KEY_ROWS) / 2;
  if (error != nullptr) {
    theme::drawCentered(fb, body, max<int16_t>(body.y, top - line), error);
  }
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
  if (length + n > MAX_BYTES) {
    refuse("Ya no caben más letras");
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
  const char *why = saveText(text); // Quien abrió dice por qué no
  if (why != nullptr) {
    refuse(why);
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

bool onEvent(const Event &event) {
  if (event.type == EventType::ButtonPressed) {
    error = nullptr; // Se lee hasta que la persona hace algo
  }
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

// Pantalla fuera de APPS[]: cuenta como la app que la abrió.
const app_manager::App APP = {"teclado", false, onEnter, nullptr,
                              onEvent,   draw,  nullptr};

} // namespace

void open(const char *initial, const char *(*save)(const char *text)) {
  strlcpy(text, initial, sizeof(text));
  saveText = save;
  app_manager::push(APP);
}

} // namespace keyboard
