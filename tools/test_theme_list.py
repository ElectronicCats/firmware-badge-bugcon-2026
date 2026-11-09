#!/usr/bin/env python3
"""
test_theme_list.py — Prueba en la PC de la lista común de las pantallas
(firmware/badge_bugcon_2026/src/ui/theme.{h,cpp}: drawList, listEvent, clip).

Compila theme.cpp y gfx/ tal cual, dibuja listas de 3, 9 y 16 renglones en
un Framebuffer de 200×200 y revisa los píxeles: el renglón elegido mide
cfg::ui::LIST_ROW_H, el texto empieza en la misma x en todas, `top` sigue a
la selección, la barra de desplazamiento sale solo si la lista no cabe (con el
bloque arriba, abajo y de alto proporcional), ↑/↓ dan la vuelta, ↑/↓
sostenidos saltan una página sin vuelta y un texto que no cabe termina en
"...". También los glifos de A y B en drawSoftkeys (con el peor caso de
ancho), la flecha centrada de drawHint y el pie de drawFooter (resultado y
pista, y el '\n' que reemplaza la pista).

Uso (biblioteca estándar + un compilador de C++ en el PATH):
  python3 -m unittest tools/test_theme_list.py -v
"""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "firmware/badge_bugcon_2026/src"
STUBS = Path(__file__).resolve().parent / "pc_stubs"
CXX = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")

PROGRAM = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui/theme.h" // Antes: badge_config.h usa los tipos de stdint.h
#include "config/badge_config.h"

static int invalidations = 0;
namespace app_manager {
void invalidate(bool) { ++invalidations; }
} // namespace app_manager

static int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      printf("FALLA línea %d: %s\n", __LINE__, #cond);                         \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

static uint8_t pixels[200 * 200 / 8];
static gfx::Framebuffer fb(pixels, 200, 200);
static const app_manager::Area BODY = {0, 14, 200, 158}; // Título y teclas
static const int16_t ROW = cfg::ui::LIST_ROW_H;

static const char *NAMES[16] = {
    "Encender", "Vol+",  "Vol-", "Silencio", "Canal+", "Canal-",
    "Arriba",   "Abajo", "Izq.", "Der.",     "OK",     "Menú",
    "Entrada",  "Atrás", "Un nombre larguísimo que no cabe en el renglón",
    "Info"};
static const char *label(size_t i, char *right) {
  if (i % 2 == 0) strcpy(right, "Guardado");
  return NAMES[i % 16];
}

static bool black(int16_t x, int16_t y) { return !fb.getPixel(x, y); }

// Filas negras seguidas en la columna x desde y.
static int run(int16_t x, int16_t y) {
  int n = 0;
  while (y + n < 200 && black(x, y + n)) ++n;
  return n;
}

// Píxeles negros en las filas [y0, y1).
static int ink(int16_t y0, int16_t y1) {
  int n = 0;
  for (int16_t y = y0; y < y1; ++y)
    for (int16_t x = 0; x < 200; ++x) n += black(x, y);
  return n;
}

// Primera columna con tinta del renglón `r` (texto negro sobre blanco).
static int firstInk(int r) {
  for (int16_t x = 0; x < 200; ++x)
    for (int16_t y = BODY.y + r * ROW; y < BODY.y + (r + 1) * ROW; ++y)
      if (black(x, y)) return x;
  return -1;
}

static app_manager::Area draw(size_t count, size_t selected, size_t &top) {
  fb.fill(gfx::Color::White);
  return theme::drawList(fb, BODY, count, selected, top, label);
}

int main() {
  const size_t visible = BODY.h / ROW;

  // 3 renglones: el elegido en negativo y de alto ROW; los demás blancos.
  size_t top = 0;
  app_manager::Area rest = draw(3, 1, top);
  CHECK(top == 0);
  CHECK(run(0, BODY.y + ROW) == ROW);
  CHECK(!black(0, BODY.y + ROW - 1) && !black(0, BODY.y + 2 * ROW));
  CHECK(rest.y == BODY.y + (int16_t)(visible * ROW));
  CHECK(rest.y + rest.h == BODY.y + BODY.h);
  const int x0 = firstInk(0);
  CHECK(x0 == firstInk(2)); // Misma x en todos los renglones
  CHECK(x0 >= BODY.x + 2 && x0 <= BODY.x + 6);

  // 9 y 16 renglones: `top` sigue a la selección.
  top = 0;
  draw(16, visible, top); // Uno debajo de lo visible: baja un renglón
  CHECK(top == 1);
  CHECK(run(0, BODY.y + (int16_t)((visible - 1) * ROW)) == ROW);
  draw(16, 15, top);
  CHECK(top == 16 - visible);
  draw(16, 0, top); // Tras la vuelta, arriba otra vez
  CHECK(top == 0);
  top = 0;
  draw(9, 8, top);
  CHECK(top == (9 > visible ? 9 - visible : 0));

  // Nada se dibuja fuera de `body`.
  fb.fill(gfx::Color::White);
  top = 0;
  theme::drawList(fb, {0, 14, 200, 3 * ROW}, 16, 0, top, label);
  for (int16_t x = 0; x < 200; ++x) CHECK(!black(x, 14 + 3 * ROW));

  // listEvent: vuelta en las dos direcciones y solo con ↑/↓ presionados.
  size_t sel = 0;
  Event up = {EventType::ButtonPressed, (uint8_t)buttons::Id::Up, 0, 0};
  Event down = {EventType::ButtonPressed, (uint8_t)buttons::Id::Down, 0, 0};
  Event a = {EventType::ButtonPressed, (uint8_t)buttons::Id::A, 0, 0};
  Event held = {EventType::ButtonLongPress, (uint8_t)buttons::Id::Down, 0, 0};
  Event released = {EventType::ButtonReleased, (uint8_t)buttons::Id::Up, 0, 0};
  invalidations = 0;
  CHECK(theme::listEvent(up, 16, sel) && sel == 15);
  CHECK(theme::listEvent(down, 16, sel) && sel == 0);
  CHECK(theme::listEvent(down, 16, sel) && sel == 1);
  CHECK(invalidations == 3);
  CHECK(!theme::listEvent(a, 16, sel) && !theme::listEvent(released, 16, sel) &&
        sel == 1);
  CHECK(!theme::listEvent(down, 0, sel)); // Lista vacía
  CHECK(invalidations == 3);

  // Sostenido: completa la página de la última lista dibujada (presionar ya
  // movió uno) y se detiene en los extremos, sin vuelta ni cuadro de más.
  Event heldUp = {EventType::ButtonLongPress, (uint8_t)buttons::Id::Up, 0, 0};
  top = 0;
  draw(16, 0, top);
  sel = 1;
  CHECK(theme::listEvent(held, 16, sel) && sel == visible);
  CHECK(theme::listEvent(held, 16, sel) && sel == 15);
  CHECK(invalidations == 5);
  CHECK(theme::listEvent(held, 16, sel) && sel == 15 && invalidations == 5);
  CHECK(theme::listEvent(up, 16, sel) && sel == 14); // Siempre llega antes
  CHECK(theme::listEvent(heldUp, 16, sel) && sel == 14 - (visible - 1));
  sel = 2;
  CHECK(theme::listEvent(heldUp, 16, sel) && sel == 0);
  // Sostener en un extremo hacia afuera: la presión da la vuelta y lo
  // sostenido la deshace (no termina a media lista).
  CHECK(theme::listEvent(up, 16, sel) && sel == 15);
  CHECK(theme::listEvent(heldUp, 16, sel) && sel == 0);
  CHECK(theme::listEvent(down, 16, sel = 15) && sel == 0);
  CHECK(theme::listEvent(held, 16, sel) && sel == 15);

  // clip: corta en caracteres completos y termina en "...".
  char text[48] = "Un nombre larguísimo que no cabe";
  theme::clip(text, sizeof(text), 80, theme::FONT);
  CHECK(gfx::Framebuffer::textWidth(text, theme::FONT) <= 80);
  CHECK(strcmp(text + strlen(text) - 3, "...") == 0);
  char fits[16] = "Vol+";
  theme::clip(fits, sizeof(fits), 80, theme::FONT);
  CHECK(strcmp(fits, "Vol+") == 0);
  char accent[12] = "ááááá"; // 2 B por carácter: no se parte ninguno
  theme::clip(accent, sizeof(accent), 27, theme::FONT);
  CHECK(strcmp(accent, "á...") == 0);
  char tiny[16] = "Encender";
  theme::clip(tiny, sizeof(tiny), 1, theme::FONT);
  CHECK(strcmp(tiny, "...") == 0);

  // Barra: sin ella si la lista cabe; con ella, el renglón elegido deja la
  // columna de la barra y 1 px, y el bloque va arriba, abajo y mide
  // max(8, pista × visibles / total).
  const int16_t barX = 200 - cfg::ui::SCROLLBAR_W;
  const int16_t trackH = (int16_t)(visible * ROW);
  top = 0;
  draw(3, 0, top);
  CHECK(black(199, BODY.y)); // Sin barra, el elegido llega al borde
  for (int16_t y = BODY.y + ROW; y < BODY.y + BODY.h; ++y)
    CHECK(!black(barX + 1, y));
  draw(16, 0, top);
  CHECK(black(barX - 2, BODY.y) && !black(barX - 1, BODY.y));
  int blockH = (int)(trackH * visible / 16);
  if (blockH < 8) blockH = 8;
  CHECK(run(barX, BODY.y) == blockH);
  CHECK(!black(barX, BODY.y + blockH));
  CHECK(black(barX + cfg::ui::SCROLLBAR_W / 2, BODY.y + trackH - 2)); // Pista
  draw(16, 15, top);
  CHECK(run(barX, BODY.y + trackH - blockH) == blockH);
  CHECK(!black(barX, BODY.y + trackH - blockH - 1));
  top = 0;
  draw(200, 0, top); // Lista larga: bloque de alto mínimo
  CHECK(run(barX, BODY.y) == 8);

  // El renglón largo (14, con "Guardado" a la derecha) se recorta: queda un
  // hueco blanco antes de la columna derecha (corrida por la barra).
  top = 5;
  draw(16, 13, top);
  CHECK(top == 5);
  const int16_t y14 = BODY.y + (int16_t)((14 - top) * ROW);
  const int16_t rightX = barX - 1 - 4 -
                         gfx::Framebuffer::textWidth("Guardado", theme::FONT);
  for (int16_t x = rightX - 5; x < rightX; ++x)
    for (int16_t y = y14; y < y14 + ROW; ++y) CHECK(!black(x, y));
  CHECK(firstInk(14 - top) == x0); // Pero sí se dibujó

  // Teclas: el glifo de A a la izquierda y el de B a la derecha (cuadro de
  // 9×11 con la letra en blanco) y, en el peor caso de ancho, ≥ 6 px en
  // blanco entre las dos etiquetas.
  fb.fill(gfx::Color::White);
  const app_manager::Area above =
      theme::drawSoftkeys(fb, {0, 0, 200, 200}, "Mantén: borrar", "Cancelar");
  const int16_t bar = above.y + above.h + 2; // Arriba de glifos y texto
  CHECK(black(1, bar) && black(9, bar + 10) && !black(10, bar));
  CHECK(black(198, bar) && black(190, bar + 10) && !black(189, bar));
  int letterA = 0, letterB = 0;
  for (int16_t x = 2; x < 9; ++x)
    for (int16_t y = bar; y < bar + 11; ++y) {
      letterA += !black(x, y);
      letterB += !black(x + 189, y);
    }
  CHECK(letterA > 5 && letterB > 5);
  const int16_t endA = 13 + gfx::Framebuffer::textWidth("Mantén: borrar",
                                                        theme::FONT);
  const int16_t startB = 186 - gfx::Framebuffer::textWidth("Cancelar",
                                                           theme::FONT);
  CHECK(startB - endA >= 6);
  for (int16_t x = endA; x < startB; ++x)
    for (int16_t y = bar; y < bar + 12; ++y) CHECK(!black(x, y));

  // Pista: flecha + texto, centrados (±1 px).
  fb.fill(gfx::Color::White);
  theme::drawHint(fb, {0, 0, 200, 200}, 50, "Opciones");
  int16_t left = 200, right = -1;
  for (int16_t x = 0; x < 200; ++x)
    for (int16_t y = 50; y < 50 + theme::FONT.lineHeight; ++y)
      if (black(x, y)) {
        if (x < left) left = x;
        right = x;
      }
  CHECK(left >= 0 && abs(left - (199 - right)) <= 1);
  int16_t shaft = 50;
  while (shaft < 62 && !black(left, shaft)) ++shaft;
  CHECK(run(left, shaft) == 3); // El asta de la flecha, de 3 px

  // Pie: resultado y pista en los dos últimos renglones del área; un '\n'
  // en el resultado reemplaza la pista (sin flecha) y "" no dibuja nada.
  const app_manager::Area box = {0, 20, 200, 100};
  const int16_t line = theme::FONT.lineHeight;
  fb.fill(gfx::Color::White);
  const app_manager::Area upper =
      theme::drawFooter(fb, box, "Guardado: Vol+", "Opciones", true);
  CHECK(upper.y == box.y && upper.h == box.h - 2 * line);
  CHECK(ink(0, 200) == ink(upper.y + upper.h, box.y + box.h)); // Solo el pie
  CHECK(ink(box.y + box.h - 2 * line, box.y + box.h - line) > 0);
  const int withArrow = ink(box.y + box.h - line, box.y + box.h);
  fb.fill(gfx::Color::White);
  theme::drawHint(fb, box, box.y + box.h - line, "Opciones");
  CHECK(withArrow == ink(0, 200)); // La pista es la de drawHint
  fb.fill(gfx::Color::White);
  theme::drawFooter(fb, box, "Memoria llena\nBorra una marca tuya", "Opciones",
                    true);
  const int replaced = ink(box.y + box.h - line, box.y + box.h);
  fb.fill(gfx::Color::White);
  theme::drawCentered(fb, box, box.y + box.h - line, "Borra una marca tuya");
  CHECK(replaced == ink(0, 200));
  fb.fill(gfx::Color::White);
  theme::drawFooter(fb, box, "", "", true);
  theme::drawFooter(fb, box, nullptr, nullptr);
  CHECK(ink(0, 200) == 0);

  printf(failures == 0 ? "ok\n" : "%d fallas\n", failures);
  return failures != 0;
}
"""


@unittest.skipIf(CXX is None, "sin compilador de C++")
class ThemeListTest(unittest.TestCase):
    def test_list(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "t.cpp"
            exe = Path(tmp) / "t"
            src.write_text(PROGRAM)
            subprocess.run([CXX, "-std=c++17", "-Wall", "-Werror",
                            f"-I{SRC}", f"-I{STUBS}", str(src),
                            str(SRC / "ui/theme.cpp"), str(SRC / "ui/icons.cpp"),
                            str(SRC / "gfx/framebuffer.cpp"),
                            *map(str, sorted((SRC / "gfx/fonts").glob("*.cpp"))),
                            "-o", str(exe)], check=True)
            out = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(out.returncode, 0, out.stdout)
            self.assertEqual(out.stdout.strip(), "ok")


if __name__ == "__main__":
    unittest.main()
