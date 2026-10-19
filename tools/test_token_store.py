#!/usr/bin/env python3
"""
test_token_store.py — Prueba en la PC del análisis de la línea `TOKENS`
(firmware/badge_bugcon_2026/src/services/token_store.h, F11.10).

El módulo es lógica sin Arduino (como services/ir_protocol.h): lo compila
tal cual, con el Arduino.h de pc_stubs (badge_config.h lo incluye de verdad)
y revisa el contrato completo:

  - `TOKENS <entrada> <salida> <caché_lect> <caché_escr> <total_7d> <meta>
    [<nombre>]`: seis enteros decimales u64 separados por un espacio y, si
    viene, el nombre de la página;
  - los errores: `badtokens` (falta o sobra un campo, no es número, el
    signo, el 0x, un doble espacio, un espacio final, un nombre vacío, de más
    de 27 B o con espacios en las orillas, un número que se desborda) y
    `full` (ya hay 8 páginas y el nombre no está entre ellas);
  - las páginas: una por nombre, en orden de llegada; las mismas cifras no
    mueven el contador de cambios y un nombre existente no crea otra página.

Uso (biblioteca estándar + un compilador de C++ en el PATH):
  python3 -m unittest tools/test_token_store.py -v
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

#include "services/token_store.h"

using token_store::Page;
using token_store::Result;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

static Page pages[cfg::desk::TOKENS_PAGES];
static uint8_t count = 0;
static const time_t NOW = 1792454400; // 2026-10-19 18:00

static Result accept(const char *arg) {
  return token_store::accept(arg, pages, count, NOW);
}

// Las líneas que el badge debe rechazar.
static void badLines() {
  count = 0;
  memset(pages, 0, sizeof(pages));
  CHECK(accept("") == Result::BadTokens);
  CHECK(accept("1") == Result::BadTokens);
  CHECK(accept("1 2 3 4 5") == Result::BadTokens);
  CHECK(accept("-1 2 3 4 5 6") == Result::BadTokens);   // El signo
  CHECK(accept("1 2 3 4 5 -6") == Result::BadTokens);
  CHECK(accept("+1 2 3 4 5 6") == Result::BadTokens);
  CHECK(accept("0x10 2 3 4 5 6") == Result::BadTokens); // No es decimal
  CHECK(accept("1.5 2 3 4 5 6") == Result::BadTokens);
  CHECK(accept("1  2 3 4 5 6") == Result::BadTokens);   // Doble espacio
  CHECK(accept("1 2 3 4 5 6 ") == Result::BadTokens);   // Espacio final
  CHECK(accept("1 2 3 4 5 6  ") == Result::BadTokens);  // Nombre vacío
  CHECK(accept("1 2 3 4 5 6  x") == Result::BadTokens); // Espacio al inicio
  CHECK(accept("1 2 3 4 5 6 x ") == Result::BadTokens); // Espacio al final
  CHECK(accept("1 2 3 4 5 99999999999999999999") ==
        Result::BadTokens); // Se desborda u64
  CHECK(count == 0); // Ninguna línea mala dejó página

  // El máximo de u64 sí cabe.
  CHECK(accept("1 2 3 4 5 18446744073709551615") == Result::Ok);
  CHECK(pages[0].goal == 18446744073709551615ULL);
  // Un nombre de 27 B sí cabe; uno de 28 no.
  char name[64];
  memset(name, 'x', 28);
  name[28] = '\0';
  char line[128];
  snprintf(line, sizeof(line), "1 2 3 4 5 6 %s", name);
  CHECK(accept(line) == Result::BadTokens);
  name[27] = '\0';
  snprintf(line, sizeof(line), "1 2 3 4 5 6 %s", name);
  CHECK(accept(line) == Result::Ok);
  CHECK(count == 2);
  // El nombre puede llevar espacios dentro ("Claude Code").
  CHECK(accept("1 2 3 4 5 6 Claude Code") == Result::Ok);
  CHECK(count == 3 && strcmp(pages[2].name, "Claude Code") == 0);
}

// Las páginas: una por nombre, en orden de llegada.
static void pagesAndChanges() {
  count = 0;
  memset(pages, 0, sizeof(pages));
  CHECK(accept("1 2 3 4 5 6") == Result::Ok);
  CHECK(count == 1);
  CHECK(pages[0].input == 1 && pages[0].output == 2 &&
        pages[0].cacheRead == 3 && pages[0].cacheWrite == 4 &&
        pages[0].week == 5 && pages[0].goal == 6);
  CHECK(strcmp(pages[0].name, "Total") == 0); // Sin nombre: "Total"
  CHECK(pages[0].at == NOW && pages[0].changes == 1);

  // Las mismas cifras: no se mueve el contador de cambios.
  CHECK(accept("1 2 3 4 5 6") == Result::Ok);
  CHECK(count == 1 && pages[0].changes == 1);
  // Unas cifras distintas: sí.
  CHECK(accept("7 2 3 4 5 6") == Result::Ok);
  CHECK(pages[0].input == 7 && pages[0].changes == 2);

  // Un nombre nuevo: página nueva, al final.
  CHECK(accept("10 20 30 40 50 60 Claude Code") == Result::Ok);
  CHECK(count == 2);
  CHECK(strcmp(pages[1].name, "Claude Code") == 0);
  CHECK(pages[1].input == 10 && pages[1].week == 50 && pages[1].goal == 60);
  // Volver a esa página la actualiza (no crea otra).
  CHECK(accept("11 20 30 40 50 60 Claude Code") == Result::Ok);
  CHECK(count == 2 && pages[1].input == 11 && pages[1].changes == 2);

  // Llenar las 8 páginas: la novena no cabe; las que ya están, sí.
  count = 0;
  memset(pages, 0, sizeof(pages));
  const char *names[cfg::desk::TOKENS_PAGES] = {
      "p0", "p1", "p2", "p3", "p4", "p5", "p6", "p7"};
  for (uint8_t i = 0; i < cfg::desk::TOKENS_PAGES; ++i) {
    char line[64];
    snprintf(line, sizeof(line), "1 1 1 1 1 1 %s", names[i]);
    CHECK(accept(line) == Result::Ok);
  }
  CHECK(count == cfg::desk::TOKENS_PAGES);
  CHECK(accept("1 1 1 1 1 1 p7") == Result::Ok);   // Ya existe: se actualiza
  CHECK(accept("1 1 1 1 1 1 p8") == Result::Full);  // Una más: no cabe
  CHECK(count == cfg::desk::TOKENS_PAGES);
  CHECK(strcmp(pages[7].name, "p7") == 0);
}

int main() {
  badLines();
  pagesAndChanges();
  printf("%s %d\n", failures ? "FAILED" : "OK", failures);
  return failures != 0;
}
"""


@unittest.skipIf(CXX is None, "sin compilador de C++")
class TokenStoreTest(unittest.TestCase):
    def test_protocol(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "t.cpp"
            src.write_text(PROGRAM)
            exe = Path(tmp) / "t"
            subprocess.run([CXX, "-std=c++17", "-Wall", "-Werror",
                            f"-I{SRC}", f"-I{STUBS}", str(src), "-o", str(exe)],
                           check=True)
            out = subprocess.run([str(exe)], text=True, capture_output=True)
            self.assertEqual(out.returncode, 0, out.stdout + out.stderr)


if __name__ == "__main__":
    unittest.main()
