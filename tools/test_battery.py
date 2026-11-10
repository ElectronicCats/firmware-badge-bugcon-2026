#!/usr/bin/env python3
"""
test_battery.py — Prueba en la PC de battery::levelFor
(firmware/badge_bugcon_2026/src/services/battery.h): los cinco niveles de la
barra de estado en sus límites y que lo consumido de más no se pasa de 0.

Uso: python3 -m unittest tools/test_battery.py -v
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
#include <stdint.h>
#include "config/badge_config.h"
#include "services/battery.h"
int main() {
  const uint32_t cap = cfg::battery::CAPACITY_UAH;
  // Justo en el límite (queda exactamente 3/4, 1/2, 1/4 o 1/10) baja de nivel.
  struct { uint32_t used; int8_t level; } cases[] = {
      {0, 100},           {cap / 4 - 1, 100},     {cap / 4, 75},
      {cap / 2 - 1, 75},  {cap / 2, 50},          {cap / 4 * 3 - 1, 50},
      {cap / 4 * 3, 25},  {cap / 10 * 9 - 1, 25}, {cap / 10 * 9, 0},
      {cap, 0},           {cap * 3, 0}};
  int bad = 0;
  for (auto &c : cases)
    if (battery::levelFor(c.used) != c.level) {
      printf("FALLA used=%u esperado=%d dio=%d\n", c.used, c.level,
             battery::levelFor(c.used));
      ++bad;
    }
  return bad;
}
"""


@unittest.skipUnless(CXX, "falta un compilador de C++")
class LevelFor(unittest.TestCase):
    def test_levels(self):
        with tempfile.TemporaryDirectory() as tmp:
            cpp, exe = Path(tmp, "t.cpp"), Path(tmp, "t")
            cpp.write_text(PROGRAM)
            subprocess.run([CXX, "-std=c++17", f"-I{SRC}", f"-I{STUBS}", str(cpp), "-o", str(exe)],
                           check=True)
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout)


if __name__ == "__main__":
    unittest.main()
