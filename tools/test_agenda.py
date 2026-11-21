#!/usr/bin/env python3
"""
test_agenda.py — Pruebas en la PC del programa del evento: que
src/services/agenda.cpp esté al día con firmware/agenda.csv, que
tools/agenda.py ordene y rechace lo que el badge no puede mostrar, y que
agenda::next() (services/agenda.h, compilado tal cual) dé la charla en curso
o la próxima.

Uso (biblioteca estándar; un compilador de C++ en el PATH para next()):
  python3 -m unittest tools/test_agenda.py -v
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agenda as m  # noqa: E402

SRC = m.ROOT / "firmware/badge_bugcon_2026/src"
CXX = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
HEADER = ",".join(m.COLUMNS) + "\n"

PROGRAM = r"""
#include <stdio.h>

#include "services/agenda.h"

using agenda::next;
using agenda::Talk;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

// Como las genera tools/agenda.py: por día y hora, sin fecha al final.
static const Talk T[] = {
    {20261120, 600, 645, "", ""},   // 0 vie 10:00-10:45
    {20261120, 630, 720, "", ""},   // 1 vie 10:30-12:00 (se encima)
    {20261121, 540, 600, "", ""},   // 2 sáb 09:00-10:00
    {0, 0, 0, "", ""},              // 3 por confirmar
};
static const size_t N = sizeof(T) / sizeof(T[0]);

int main() {
  CHECK(next(T, N, 20261019, 0) == 0);     // Antes del evento
  CHECK(next(T, N, 20261120, 599) == 0);   // Justo antes
  CHECK(next(T, N, 20261120, 600) == 0);   // En curso
  CHECK(next(T, N, 20261120, 644) == 0);
  CHECK(next(T, N, 20261120, 645) == 1);   // Terminó la 0; la 1 sigue
  CHECK(next(T, N, 20261120, 720) == 2);   // Fin del viernes → sábado
  CHECK(next(T, N, 20261121, 0) == 2);
  CHECK(next(T, N, 20261121, 600) == -1);  // Terminó: la 3 no cuenta
  CHECK(next(T, N, 20261122, 0) == -1);
  CHECK(next(T + 3, 1, 20261120, 0) == -1); // Solo por confirmar

  tm local = {};
  local.tm_year = 2026 - 1900;
  local.tm_mon = 10;
  local.tm_mday = 21;
  CHECK(agenda::dateOf(local) == 20261121);
  return failures != 0;
}
"""


class GeneratorTest(unittest.TestCase):
    def read(self, rows):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "agenda.csv"
            path.write_text(HEADER + rows, encoding="utf-8")
            return m.read(path)

    def test_up_to_date(self):
        self.assertEqual(m.OUTPUT.read_text(encoding="utf-8"),
                         m.generate(m.read()),
                         "corre ./tools/agenda.py --all")

    def test_order_and_texts(self):
        talks = self.read(
            ",,,,Sin fecha,\n"
            "2026-11-21,09:00,10:00,Sala 2,B,Charla del sábado\n"
            "2026-11-20,16:00,16:45,Sala 1,C,Tarde\n"
            "2026-11-20,10:00,10:45,Sala 1,Andrés Sabas,Mañana\n"
            "2026-11-20,,,,Sin hora,\n")
        self.assertEqual([t["ponente"] for t in talks],
                         ["Andrés Sabas", "C", "B", "Sin fecha", "Sin hora"])
        self.assertEqual(m.row(talks[0]), "Vie 10:00 Mañana")
        self.assertEqual(m.when(talks[2]), "Sáb 21 nov 09:00-10:00")
        self.assertEqual(m.when(talks[4]), "Vie 20 nov, hora por confirmar")
        self.assertEqual(m.row(talks[3]), "--- --:-- Título por confirmar")
        cpp = m.generate(talks)
        self.assertIn('{20261120, 600, 645, "Vie 10:00 Mañana",', cpp)
        self.assertIn('{0, 0, 0, "Vie --:-- Título por confirmar",', cpp)

    def test_wraps_and_escapes(self):
        t = self.read('2026-11-20,10:00,11:00,A,"Dice ""hola""",'
                      + "palabra " * 12 + "\n")[0]
        lines = m.detail(t).split("\n")
        self.assertTrue(all(len(line) <= m.LINE for line in lines))
        self.assertIn(r'\"hola\"', m.generate([t]))

    def test_rejects(self):
        for rows in ["",                                   # Sin charlas
                     "2026-11-20,10:00,11:00,A,,T\n",      # Sin ponente
                     "20/11/2026,10:00,11:00,A,P,T\n",     # Día
                     "2026-11-20,10h,11:00,A,P,T\n",       # Hora
                     "2026-11-20,11:00,10:00,A,P,T\n",     # Fin antes
                     "2026-11-20,10:00,11:00,A,P,Ataque ✓\n",  # Sin glifo
                     "2026-11-20,10:00,11:00,A,P," + "x " * 200 + "\n"]:
            with self.subTest(rows=rows), self.assertRaises(SystemExit):
                m.generate(self.read(rows))


@unittest.skipIf(CXX is None, "sin compilador de C++")
class NextTest(unittest.TestCase):
    def test_next(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "t.cpp"
            src.write_text(PROGRAM)
            exe = Path(tmp) / "t"
            subprocess.run([CXX, "-std=c++17", "-Wall", "-Werror",
                            f"-I{SRC}", str(src), "-o", str(exe)], check=True)
            out = subprocess.run([str(exe)], text=True, capture_output=True)
            self.assertEqual(out.returncode, 0, out.stdout + out.stderr)


if __name__ == "__main__":
    unittest.main()
