#!/usr/bin/env python3
"""
test_ir_remote.py — Prueba en la PC de las marcas y botones del control
remoto universal (firmware/badge_bugcon_2026/src/services/ir_remote.{h,cpp}).

Compila ir_remote.cpp tal cual con un storage:: propio que guarda cada
registro como un archivo en un directorio temporal (cabecera con versión,
como el de LittleFS) y lo corre en dos fases, como dos arranques del badge:
lo que la primera guardó (marcas propias y lecturas por botón) debe seguir
en la segunda. Las lecturas son los códigos reales de services/ir_codes.cpp
(los de TV-Gone): cada uno se guarda reconocido (protocolo, dirección y
comando, versión 2) y al repetirse sale como una pulsación limpia de su
código con su portadora (services/ir_protocol.h): lo que remote::send()
pasa a ir_link::sendCode(). "Otro" y los botones de la versión 1 van en
crudo.

Uso (biblioteca estándar + un compilador de C++ en el PATH):
  python3 -m unittest tools/test_ir_remote.py -v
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
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "services/ir_codes.h"
#include "services/ir_protocol.h"
#include "services/ir_remote.h"
#include "services/storage.h"

// --- storage:: sobre archivos de la PC ---------------------------------------
static const char *dirPath = nullptr;
static size_t fakeUsed = 0; // Lo que fsInfo() dice que está ocupado
static bool failSave = false; // save() falla (flash llena o dañada)
static const size_t TOTAL = 0x170000;

static void path(char *out, const char *name) {
  snprintf(out, 512, "%s/%s", dirPath, name);
}
namespace storage {
bool fsInfo(size_t &total, size_t &used) {
  total = TOTAL;
  used = fakeUsed;
  return true;
}
bool save(const char *name, uint16_t version, const void *data, size_t n) {
  if (failSave) return false;
  char p[512];
  path(p, name);
  FILE *f = fopen(p, "wb");
  if (!f) return false;
  fwrite(&version, 2, 1, f);
  fwrite(data, 1, n, f);
  return fclose(f) == 0;
}
int32_t load(const char *name, uint16_t &version, void *data, size_t cap) {
  char p[512];
  path(p, name);
  FILE *f = fopen(p, "rb");
  if (!f) return -1;
  fread(&version, 2, 1, f);
  static char buf[8192];
  const size_t n = fread(buf, 1, sizeof(buf), f);
  fclose(f);
  if (n > cap) return -1;
  memcpy(data, buf, n);
  return static_cast<int32_t>(n);
}
bool exists(const char *name) {
  char p[512];
  path(p, name);
  FILE *f = fopen(p, "rb");
  if (f) fclose(f);
  return f != nullptr;
}
bool remove(const char *name) {
  char p[512];
  path(p, name);
  return ::remove(p) == 0;
}
void list(void (*fn)(const char *, void *), void *ctx) {
  DIR *d = opendir(dirPath);
  for (dirent *e = readdir(d); e; e = readdir(d)) fn(e->d_name, ctx);
  closedir(d);
}
} // namespace storage

// --- Prueba ------------------------------------------------------------------
static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  ++failures; } } while (0)

using namespace ir_remote;
const ir_codes::Code &code(size_t i) { return ir_codes::CODES[i]; }

// El botón se guardó reconocido (parsed) y sale como una pulsación limpia
// del código: los tiempos de encode(), su protocolo, dirección, comando y
// portadora.
static bool holds(uint8_t brand, uint8_t button, size_t c) {
  uint16_t d[cfg::remote::MAX_DURATIONS], want[ir_protocol::MAX_ENCODED];
  bool parsed = false;
  const size_t n = load(brand, button, d, false, &parsed);
  const ir_protocol::Message m =
      ir_protocol::decode(code(c).durations, code(c).length);
  const ir_protocol::Message got = ir_protocol::decode(d, n);
  return parsed && n == ir_protocol::encode(m, false, want) &&
         memcmp(d, want, n * 2) == 0 && got.variant == m.variant &&
         got.address == m.address && got.command == m.command &&
         got.variant->carrierHz == code(c).carrierHz;
}
static bool learnCode(uint8_t brand, uint8_t button, size_t c) {
  return save(brand, button, code(c).durations, code(c).length);
}

static void phase1() {
  // Marcas fijas y botones con nombre; los huecos propios, libres.
  CHECK(strcmp(brandName(0), "Samsung") == 0);
  CHECK(!isUserBrand(0) && isUserBrand(PRESET_BRANDS));
  for (uint8_t b = PRESET_BRANDS; b < BRANDS; ++b) CHECK(brandName(b) == nullptr);
  CHECK(strcmp(buttonName(0), "Encender") == 0 && buttonName(BUTTONS) == nullptr);
  for (uint8_t k = 0; k < BUTTONS; ++k) CHECK(strchr(buttonName(k), ' ') == nullptr);

  // Marcas propias: sin espacios de más, nada vacío, repetido ni largo.
  const int tv = addBrand("  Mi TV  ");
  CHECK(tv == PRESET_BRANDS && strcmp(brandName(tv), "Mi TV") == 0);
  CHECK(addBrand("") == NAME_EMPTY && addBrand("   ") == NAME_EMPTY);
  CHECK(addBrand("Mi TV") == NAME_TAKEN && addBrand("Samsung") == NAME_TAKEN);
  CHECK(addBrand("12345678901234567") == NAME_EMPTY); // 17 B
  failSave = true;
  CHECK(addBrand("Barra") == NAME_NOT_SAVED && brandName(tv + 1) == nullptr);
  failSave = false;
  const int pro = addBrand("Proyector Epson"); // 15 B
  CHECK(pro == PRESET_BRANDS + 1);

  // Varias lecturas por marca, cada una en su botón, en una fija y una propia.
  CHECK(learnCode(0, 0, 0));  // Samsung › Encender = Samsung32
  CHECK(learnCode(0, 1, 3));  // Samsung › Vol+ = Sony (lo que sea: es crudo)
  CHECK(learnCode(0, 15, 6)); // Samsung › Play/Pausa = Panasonic
  CHECK(learnCode(tv, 0, 7)); // Mi TV › Encender = RC6
  CHECK(learnCode(tv, 2, 9)); // Mi TV › Vol- = RCA
  CHECK(learnCode(pro, 0, 10));
  CHECK(holds(0, 0, 0) && holds(0, 1, 3) && holds(0, 15, 6));
  CHECK(holds(tv, 0, 7) && holds(tv, 2, 9) && holds(pro, 0, 10));

  uint16_t masks[BRANDS];
  learned(masks);
  CHECK(masks[0] == (1u | 2u | 0x8000u));
  CHECK(masks[tv] == (1u | 4u) && masks[pro] == 1u);
  for (uint8_t b = 1; b < BRANDS; ++b)
    if (b != tv && b != pro) CHECK(masks[b] == 0);

  // Renombrar: sin espacios de más, sus botones se quedan; su mismo nombre
  // vale, el de otra marca no; las fijas y los huecos no se renombran.
  CHECK(renameBrand(tv, " Sala ") == tv && strcmp(brandName(tv), "Sala") == 0);
  CHECK(holds(tv, 0, 7) && holds(tv, 2, 9));
  CHECK(renameBrand(tv, "Sala") == tv && renameBrand(tv, "Samsung") == NAME_TAKEN);
  CHECK(renameBrand(tv, " ") == NAME_EMPTY && strcmp(brandName(tv), "Sala") == 0);
  CHECK(renameBrand(0, "X") == NAME_NOT_SAVED);
  CHECK(renameBrand(PRESET_BRANDS + 2, "X") == NAME_NOT_SAVED);
  failSave = true;
  CHECK(renameBrand(tv, "Cuarto") == NAME_NOT_SAVED);
  failSave = false;
  CHECK(strcmp(brandName(tv), "Sala") == 0);

  // Volver a aprender un botón solo cambia ése.
  CHECK(learnCode(0, 1, 5));
  CHECK(holds(0, 1, 5) && holds(0, 0, 0) && holds(0, 15, 6) && holds(tv, 0, 7));

  // Lecturas inválidas o sin marca: no se guardan.
  const uint16_t odd[3] = {9000, 4500, 560};
  CHECK(!save(0, 2, odd, 2) && !save(0, 2, odd, 0));
  CHECK(!save(0, BUTTONS, odd, 3) && !save(PRESET_BRANDS + 2, 0, odd, 3));
  static uint16_t big[cfg::remote::MAX_DURATIONS + 1] = {};
  CHECK(!save(0, 2, big, cfg::remote::MAX_DURATIONS + 1));
  // Sin lugar fuera de la reserva del álbum: tampoco.
  fakeUsed = TOTAL - cfg::remote::FS_RESERVE_BYTES;
  CHECK(!hasRoom() && !save(0, 2, odd, 3));
  fakeUsed = 0;
  CHECK(hasRoom() && save(0, 2, odd, 3));
  CHECK(erase(0, 2) && erase(0, 2)); // Borrar dos veces: ya no existe
  learned(masks);
  CHECK(masks[0] == (1u | 2u | 0x8000u));

  // "Otro" se guarda y se repite en crudo, tal cual.
  bool parsed = true;
  CHECK(save(0, 3, odd, 3) && load(0, 3, big, false, &parsed) == 3 && !parsed);
  CHECK(memcmp(big, odd, 6) == 0);
  // Un botón de la versión 1 (en crudo, aunque se reconozca) se sigue leyendo.
  CHECK(storage::save("ir0_3.bin", 1, code(0).durations, code(0).length * 2));
  CHECK(load(0, 3, big, false, &parsed) == code(0).length && !parsed);
  CHECK(memcmp(big, code(0).durations, code(0).length * 2) == 0);
  // Otra versión, otro tamaño o un protocolo desconocido: no se carga.
  struct { char protocol[12]; uint32_t address, command; } p = {"NEC", 4, 8};
  CHECK(storage::save("ir0_3.bin", 2, &p, sizeof(p)) && load(0, 3, big) > 0);
  CHECK(storage::save("ir0_3.bin", 3, &p, sizeof(p)) && load(0, 3, big) == 0);
  CHECK(storage::save("ir0_3.bin", 2, &p, 16) && load(0, 3, big) == 0);
  strcpy(p.protocol, "Otro");
  CHECK(storage::save("ir0_3.bin", 2, &p, sizeof(p)) && load(0, 3, big) == 0);
  memset(p.protocol, 'N', sizeof(p.protocol)); // Sin terminador
  CHECK(storage::save("ir0_3.bin", 2, &p, sizeof(p)) && load(0, 3, big) == 0);
  // La dirección o el comando no caben en los bits del protocolo (NEC: 8+8).
  strcpy(p.protocol, "NEC");
  p.address = 0x1FF;
  CHECK(storage::save("ir0_3.bin", 2, &p, sizeof(p)) && load(0, 3, big) == 0);
  p.address = 4;
  p.command = 0x100;
  CHECK(storage::save("ir0_3.bin", 2, &p, sizeof(p)) && load(0, 3, big) == 0);
  p.command = 8;
  CHECK(storage::save("ir0_3.bin", 2, &p, sizeof(p)) && load(0, 3, big) > 0);
  // En crudo: truncado (par), con un tiempo en 0 o vacío no se carga; el
  // botón sigue contando como aprendido (la app lo muestra "(dañado)").
  const uint16_t zero[3] = {9000, 0, 560};
  CHECK(putRaw(0, 3, 1, odd, 4) && load(0, 3, big) == 0);
  CHECK(putRaw(0, 3, 1, zero, 6) && load(0, 3, big) == 0);
  CHECK(putRaw(0, 3, 1, odd, 0) && load(0, 3, big) == 0);
  CHECK(putRaw(0, 3, 3, odd, 6) && load(0, 3, big) == 0); // Versión 3
  uint16_t masks3[BRANDS];
  learned(masks3);
  CHECK(masks3[0] & (1u << 3));
  CHECK(!putRaw(0, BUTTONS, 1, odd, 6) && !putRaw(BRANDS, 0, 1, odd, 6));
  CHECK(putRaw(0, 3, 1, odd, 6) && load(0, 3, big) == 3);
  // Toda portadora que sale de decode() está en el rango de setCarrier().
  for (size_t i = 0; i <= ir_protocol::VARIANT_COUNT; ++i) {
    const uint32_t hz = (i < ir_protocol::VARIANT_COUNT
                             ? ir_protocol::VARIANTS[i] : ir_protocol::UNKNOWN).carrierHz;
    CHECK(hz >= cfg::ir::CARRIER_MIN_HZ && hz <= cfg::ir::CARRIER_MAX_HZ);
  }
  CHECK(erase(0, 3));
  // Importar un .ir: nombres de Flipper distintos por botón; saveParsed()
  // guarda lo mismo que aprender el código y rechaza lo que load() no leería.
  CHECK(strcmp(flipperName(0), "Power") == 0 && flipperName(BUTTONS) == nullptr);
  for (uint8_t a = 0; a < BUTTONS; ++a)
    for (uint8_t c = a + 1; c < BUTTONS; ++c)
      CHECK(strcmp(flipperName(a), flipperName(c)) != 0);
  const ir_protocol::Variant *nec = ir_protocol::byName("NEC");
  const ir_protocol::Variant *ext = ir_protocol::byName("NECext");
  CHECK(nec && ext && saveParsed(0, 3, {nec, 4, 8, false}));
  parsed = false;
  size_t got = load(0, 3, big, false, &parsed);
  ir_protocol::Message back = ir_protocol::decode(big, got);
  CHECK(parsed && back.variant == nec && back.address == 4 && back.command == 8);
  CHECK(saveParsed(0, 3, {ext, 0x1234, 0xABCD, false}));
  back = ir_protocol::decode(big, load(0, 3, big, false, &parsed));
  CHECK(back.variant == ext && back.address == 0x1234 && back.command == 0xABCD);
  CHECK(!saveParsed(0, 3, {nec, 0x100, 8, false}));        // No cabe
  CHECK(!saveParsed(0, 3, {nec, 4, 0x100, false}));
  CHECK(!saveParsed(0, 3, {&ir_protocol::UNKNOWN, 0, 0, false}));
  CHECK(!saveParsed(0, 3, {nec, 4, 8, true}));             // Repetición
  CHECK(!saveParsed(0, 3, {nullptr, 4, 8, false}));
  CHECK(!saveParsed(0, BUTTONS, {nec, 4, 8, false}));
  CHECK(!saveParsed(PRESET_BRANDS + 2, 0, {nec, 4, 8, false})); // Hueco libre
  fakeUsed = TOTAL - cfg::remote::FS_RESERVE_BYTES;
  CHECK(!saveParsed(0, 4, {nec, 4, 8, false}));
  fakeUsed = 0;
  failSave = true;
  CHECK(!saveParsed(0, 4, {nec, 4, 8, false}));
  failSave = false;
  CHECK(load(0, 4, big) == 0 && erase(0, 3));
  // RC6 (Mi TV › Encender): el toggle cambia la trama, NEC no.
  static uint16_t other[cfg::remote::MAX_DURATIONS];
  size_t n = load(tv, 0, big, false);
  CHECK(n > 0 && (load(tv, 0, other, true) != n || memcmp(big, other, n * 2)));
  n = load(0, 1, big, false); // Samsung › Vol+ = Toshiba (NEC)
  CHECK(n > 0 && load(0, 1, other, true) == n && !memcmp(big, other, n * 2));

  // Archivos que no son de un botón no cuentan.
  CHECK(storage::save("ir0_3.bin.tmp", 1, odd, 6));
  CHECK(storage::save("ir99_1.bin", 1, odd, 6));
  CHECK(storage::save("ir0_16.bin", 1, odd, 6));
  CHECK(storage::save("irx_1.bin", 1, odd, 6));
  learned(masks);
  CHECK(masks[0] == (1u | 2u | 0x8000u));

  // Las fijas no se borran; una propia, con sus botones.
  CHECK(!removeBrand(0) && !removeBrand(PRESET_BRANDS + 2));
  CHECK(removeBrand(pro) && brandName(pro) == nullptr);
  CHECK(load(pro, 0, big) == 0);
  // Un botón huérfano en el hueco (remote.bin perdido) no pasa a la nueva.
  CHECK(storage::save("ir13_4.bin", 1, odd, 6));
  CHECK(addBrand("Barra") == pro && load(pro, 4, big) == 0);

  // Llenar los huecos propios.
  char name[16];
  int last = 0;
  for (int i = 0; (last = addBrand((snprintf(name, sizeof(name), "M%d", i), name))) >= 0; ++i) {}
  CHECK(last == NAME_FULL);
  for (uint8_t b = 0; b < BRANDS; ++b) CHECK(brandName(b) != nullptr);
  CHECK(removeBrand(BRANDS - 1));
}

// Segundo arranque: lo guardado sigue con su marca.
static void phase2() {
  CHECK(strcmp(brandName(PRESET_BRANDS), "Sala") == 0);
  CHECK(strcmp(brandName(PRESET_BRANDS + 1), "Barra") == 0);
  CHECK(brandName(BRANDS - 1) == nullptr);
  CHECK(holds(0, 0, 0) && holds(0, 1, 5) && holds(0, 15, 6));
  CHECK(holds(PRESET_BRANDS, 0, 7) && holds(PRESET_BRANDS, 2, 9));

  // "Borrar datos": todo, también los 8 botones de la versión anterior.
  const uint16_t odd[3] = {9000, 4500, 560};
  CHECK(storage::save("remote3.bin", 1, odd, 6));
  CHECK(reset());
  uint16_t masks[BRANDS];
  learned(masks);
  for (uint8_t b = 0; b < BRANDS; ++b) CHECK(masks[b] == 0);
  for (uint8_t b = PRESET_BRANDS; b < BRANDS; ++b) CHECK(brandName(b) == nullptr);
  CHECK(!storage::exists("remote3.bin") && !storage::exists("remote.bin"));
}

int main(int argc, char **argv) {
  dirPath = argv[1];
  if (strcmp(argv[2], "1") == 0) phase1(); else phase2();
  printf("%s %d\n", failures ? "FAILED" : "OK", failures);
  return failures != 0;
}
"""


@unittest.skipIf(CXX is None, "sin compilador de C++")
class IrRemoteTest(unittest.TestCase):
    def test_brands_and_buttons(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "t.cpp"
            src.write_text(PROGRAM)
            exe = Path(tmp) / "t"
            subprocess.run([CXX, "-std=c++17", "-Wall", "-Werror",
                            f"-I{SRC}", f"-I{STUBS}", str(src),
                            str(SRC / "services/ir_remote.cpp"),
                            str(SRC / "services/ir_protocol.cpp"),
                            str(SRC / "services/ir_codes.cpp"), "-o",
                            str(exe)], check=True)
            fs = Path(tmp) / "fs"
            fs.mkdir()
            for phase in ("1", "2"):
                with self.subTest(phase=phase):
                    out = subprocess.run([str(exe), str(fs), phase],
                                         text=True, capture_output=True)
                    self.assertEqual(out.returncode, 0, out.stdout)


if __name__ == "__main__":
    unittest.main()
