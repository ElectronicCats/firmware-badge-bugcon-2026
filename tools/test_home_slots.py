#!/usr/bin/env python3
"""
test_home_slots.py — Prueba en la PC de ←/→ en el gafete
(firmware/badge_bugcon_2026/src/services/slots.{h,cpp}: exists, active, next).

Compila slots.cpp tal cual con un services/storage falso en memoria y hace lo
mismo que apps/home al presionar ←/→ (from = active(), to = next(from, ±1),
setHome(to)). Casos: todos vacíos (se queda en la plantilla), un solo slot
lleno, varios con huecos, un slot que se llena o deja de estar lleno mientras
se navega y un inicio que apunta a un slot vacío.

Uso (biblioteca estándar + un compilador de C++ en el PATH):
  python3 -m unittest tools/test_home_slots.py -v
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
#include <string.h>
#include <map>
#include <string>
#include <vector>
#include "services/slots.h"
#include "services/storage.h"
#include "config/badge_config.h"

// LittleFS falso: nombre -> bytes.
static std::map<std::string, std::vector<uint8_t>> files;
namespace storage {
bool save(const char *name, uint16_t, const void *data, size_t length) {
  const uint8_t *p = static_cast<const uint8_t *>(data);
  files[name].assign(p, p + length);
  return true;
}
int32_t load(const char *name, uint16_t &version, void *data, size_t capacity) {
  auto it = files.find(name);
  if (it == files.end() || it->second.size() > capacity) return -1;
  memcpy(data, it->second.data(), it->second.size());
  version = 1;
  return static_cast<int32_t>(it->second.size());
}
bool exists(const char *name) { return files.count(name) != 0; }
bool remove(const char *name) { return files.erase(name) != 0; }
} // namespace storage

static int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      printf("FALLA línea %d: %s\n", __LINE__, #cond);                         \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

static const uint8_t T = slots::NONE; // La plantilla
static uint8_t image[cfg::slots::BYTES];

static void fill(uint8_t n) { CHECK(slots::save(n, image)); }
static void empty(uint8_t n) {
  char name[12];
  snprintf(name, sizeof(name), "slot%u.bin", n);
  storage::remove(name);
}
static void emptyAll() {
  for (uint8_t n = 0; n < cfg::slots::COUNT; ++n) empty(n);
}

// Lo que hace apps/home con ←/→; devuelve lo que queda en pantalla.
static uint8_t press(int step) {
  const uint8_t from = slots::active();
  const uint8_t to = slots::next(from, step);
  if (to != from) CHECK(slots::setHome(to));
  return slots::active();
}

int main() {
  static_assert(cfg::slots::COUNT == 4, "los casos suponen 4 slots");

  // Todos vacíos: ←/→ se quedan en la plantilla.
  CHECK(slots::active() == T);
  for (int i = 0; i < 6; ++i) CHECK(press(i % 2 ? 1 : -1) == T);
  CHECK(slots::home() == T);

  // Solo el slot 2: plantilla <-> 2, en las dos direcciones.
  fill(2);
  CHECK(press(1) == 2);
  CHECK(press(1) == T);
  CHECK(press(-1) == 2);
  CHECK(press(-1) == T);
  CHECK(slots::next(T, 1) == 2 && slots::next(2, 1) == T);

  // 0 y 3 con huecos en 1 y 2: plantilla -> 0 -> 3 -> plantilla, y al revés.
  emptyAll();
  fill(0);
  fill(3);
  CHECK(press(1) == 0);
  CHECK(press(1) == 3);
  CHECK(press(1) == T);
  CHECK(press(-1) == 3);
  CHECK(press(-1) == 0);
  CHECK(press(-1) == T);
  // 1 y 3: el hueco del 2 y el 0 vacío se saltan.
  emptyAll();
  fill(1);
  fill(3);
  CHECK(slots::next(T, 1) == 1 && slots::next(1, 1) == 3 &&
        slots::next(3, 1) == T);
  CHECK(slots::next(T, -1) == 3 && slots::next(3, -1) == 1 &&
        slots::next(1, -1) == T);
  // Los cuatro llenos: el ciclo completo.
  fill(0);
  fill(2);
  for (uint8_t n = 0; n < 4; ++n) CHECK(press(1) == n);
  CHECK(press(1) == T);

  // Mientras se navega, el configurador llena un slot del hueco: entra al ciclo.
  emptyAll();
  fill(0);
  fill(3);
  CHECK(press(1) == 0);
  fill(1);
  CHECK(press(1) == 1);
  CHECK(press(1) == 3);

  // El slot en pantalla deja de estar lleno: el gafete pasa a la plantilla y
  // la siguiente → sigue desde ahí, sin saltar a un slot vacío.
  empty(3);
  CHECK(slots::home() == 3);   // home.bin quedó apuntando a él
  CHECK(slots::active() == T); // pero se dibuja la plantilla
  CHECK(press(1) == 0);
  CHECK(press(-1) == T);
  // Se vacían todos con el inicio en uno: plantilla y ←/→ no se mueven.
  CHECK(press(1) == 0);
  emptyAll();
  CHECK(slots::active() == T);
  CHECK(press(1) == T);
  CHECK(press(-1) == T);

  // Un `from` que no es slot cuenta como la plantilla.
  fill(2);
  CHECK(slots::next(7, 1) == 2 && slots::next(7, -1) == 2);

  printf(failures == 0 ? "ok\n" : "%d fallas\n", failures);
  return failures != 0;
}
"""


@unittest.skipIf(CXX is None, "sin compilador de C++")
class HomeSlotsTest(unittest.TestCase):
    def test_navigation(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "t.cpp"
            exe = Path(tmp) / "t"
            src.write_text(PROGRAM)
            subprocess.run([CXX, "-std=c++17", "-Wall", "-Werror",
                            f"-I{SRC}", f"-I{STUBS}", str(src),
                            str(SRC / "services/slots.cpp"),
                            "-o", str(exe)], check=True)
            out = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(out.returncode, 0, out.stdout)
            self.assertEqual(out.stdout.strip(), "ok")


if __name__ == "__main__":
    unittest.main()
