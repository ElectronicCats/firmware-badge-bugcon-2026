#!/usr/bin/env python3
"""
test_villa_tour.py — Prueba en la PC de services/villa_tour.h: qué dorsales son
maestros, su villa y el conteo de villas visitadas sobre un album::find() de
prueba. Uso: python3 -m unittest tools/test_villa_tour.py -v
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
#include <set>

#include "services/villa_tour.h"

static std::set<uint16_t> have;  // Dorsales de asistente en el "álbum"
static album::Entry entry;
namespace album {
const Entry *find(uint8_t type, uint16_t number) {
  return type == card::ATTENDEE && have.count(number) ? &entry : nullptr;
}
}

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

int main() {
  using namespace villa_tour;
  CHECK(!isMaster(900) && isMaster(901) && isMaster(910) && !isMaster(911));
  CHECK(!isMaster(0) && !isMaster(17) && !isMaster(999));
  CHECK(villaOf(901) == 0 && villaOf(910) == 9);
  CHECK(villaOf(17) == card::NONE && villaOf(911) == card::NONE);

  CHECK(visitedCount() == 0);
  have = {17, 400, 999, 900, 911};  // Ninguno es maestro
  CHECK(visitedCount() == 0);
  have.insert(903);
  CHECK(visited(2) && !visited(3) && visitedCount() == 1);
  CHECK(!visited(10) && !visited(card::NONE));
  for (int v = 0; v < 10; ++v) have.insert(901 + v);  // 903 repetido
  CHECK(visitedCount() == 10);
  printf(failures ? "FAIL\n" : "OK\n");
  return failures;
}
"""


@unittest.skipUnless(CXX, "falta un compilador de C++")
class VillaTourTest(unittest.TestCase):
    def test_villa_tour(self):
        with tempfile.TemporaryDirectory() as tmp:
            cpp, exe = Path(tmp, "t.cpp"), Path(tmp, "t")
            cpp.write_text(PROGRAM)
            subprocess.run([CXX, "-std=c++17", "-Wall", "-Werror", f"-I{STUBS}",
                            f"-I{SRC}", str(cpp), "-o", str(exe)],
                           check=True)
            out = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(out.returncode, 0, out.stdout)


if __name__ == "__main__":
    unittest.main()
