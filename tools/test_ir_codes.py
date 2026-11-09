#!/usr/bin/env python3
"""
test_ir_codes.py — Pruebas en la PC de tools/ir_codes.py: que
src/services/ir_codes.cpp esté al día y que cada código, decodificado con un
lector independiente de los codificadores, devuelva sus datos. También
compila src/services/ir_protocol.cpp (control remoto universal) y revisa
que cada código dé el protocolo, la dirección y el comando que muestra
Flipper Zero, con la portadora de la base, también con la distorsión del
TSOP, y que ninguna trama BugBeam pase por un control. Los codificadores
(ir_protocol::encode) dan los mismos tiempos que el script y decode() de lo
que escriben devuelve el mensaje.

Uso (biblioteca estándar; un compilador de C++ en el PATH para ir_protocol):
  python3 -m unittest tools/test_ir_codes.py -v
"""
import os
import random
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ir_codes as m  # noqa: E402


GAP_US = 5000  # Más que cualquier espacio dentro de una trama (4.5 ms)


def near(value, target):
    return abs(value - target) <= target * 0.1


def split(durations):
    """Tramas y los silencios entre ellas. Parte en GAP_US (no en el
    FRAME_GAP_US del RX) para separar también las repeticiones de RCA."""
    frames, silences, frame = [], [], []
    for i, d in enumerate(durations):
        if i % 2 and d >= GAP_US:
            frames.append(frame)
            silences.append(d)
            frame = []
        else:
            frame.append(d)
    return frames + [frame], silences


def read_spaces(frame, header, zero, one):
    """Distancia de pulso: el bit va en el espacio que sigue a la marca."""
    if header:
        assert near(frame[0], header[0]) and near(frame[1], header[1])
        frame = frame[2:]
    value = 0
    for space in frame[1::2]:
        assert near(space, zero) or near(space, one), space
        value = value << 1 | near(space, one)
    return value, len(frame) // 2


def read_halves(frame, t, first_level=1):
    """Bifase: niveles por medio bit (1 = marca)."""
    levels, level = [], first_level
    for d in frame:
        n = round(d / t)
        assert near(d, n * t), d
        levels += [level] * n
        level ^= 1
    return levels


class IrCodesTest(unittest.TestCase):

    def test_generated_file_is_current(self):
        self.assertEqual(m.OUTPUT.read_text(encoding="utf-8"), m.generate(),
                         "corre ./tools/ir_codes.py --all")

    def test_codes_decode_back(self):
        for brand, protocol, data, regions in m.CODES:
            with self.subTest(brand=brand):
                d = m.encode(protocol, data)
                self.assertEqual(len(d) % 2, 1, "debe terminar en marca")
                self.assertTrue(all(0 < x <= 0xFFFF for x in d))
                self.assertEqual(self.decode(protocol, d), data)
                self.assertTrue(regions and set(regions) <= set(m.REGIONS))

    def decode(self, protocol, d):
        _, _, _, period, gap, _ = m.PROTOCOLS[protocol]
        frames, silences = split(d)
        for frame, silence in zip(frames, silences):  # Periodo recortado
            self.assertEqual(silence, min(period - sum(frame) if period
                                          else gap, m.MAX_SILENCE_US))
        # Pulsación y repeticiones: NEC con su código de repetición,
        # Sony con una trama más, los demás con la pulsación completa.
        press = {"sirc12": 3, "sharp": 2}.get(protocol, 1)
        unit = 1 if protocol == "sirc12" else press
        self.assertEqual(len(frames), press + unit * m.REPEATS)
        repeats, frames = frames[press:], frames[:press]
        self.assertEqual(repeats, ([m.NEC_REPEAT] if protocol == "nec"
                                   else frames[:unit]) * m.REPEATS)
        if protocol in ("nec", "samsung32", "kaseikyo", "rca"):
            header = {"nec": (9000, 4500), "samsung32": (4500, 4500),
                      "kaseikyo": (3456, 1728), "rca": (4000, 4000)}[protocol]
            zero, one = {"kaseikyo": (432, 1296), "rca": (1000, 2000)}.get(
                protocol, (560, 1690))
            self.assertEqual(len(frames), 1)
            value, bits = read_spaces(frames[0], header, zero, one)
            self.assertEqual(bits, m.PROTOCOLS[protocol][1])
            return value
        if protocol == "sharp":
            first, second = (read_spaces(f, (), 680, 1680)[0] for f in frames)
            self.assertEqual(second, first ^ 0x3FF)  # Comando invertido
            return first
        if protocol == "sirc12":
            values = set()
            for f in frames:
                bits = [near(mark, 1200) for mark in f[2::2]]
                values.add(int("".join("01"[b] for b in bits), 2))
            self.assertEqual(len(values), 1)
            return values.pop()
        if protocol == "rc5":  # El espacio inicial del 1er bit no se manda
            levels = [0] + read_halves(frames[0], 889)
            levels += [0] * (len(levels) % 2)
            bits = [levels[i + 1] for i in range(0, len(levels), 2)]
            self.assertEqual(bits[:3], [1, 1, 0])  # Inicio y toggle
            return int("".join(map(str, bits[3:])), 2)
        if protocol == "rc6":
            levels = read_halves(frames[0], 444.44)
            self.assertEqual(levels[:8], [1] * 6 + [0] * 2)  # Líder
            levels = levels[8:] + [0] * (len(levels) % 2)
            bits = [levels[i] for i in range(0, 8, 2)]  # Inicio y modo 0
            self.assertEqual(bits, [1, 0, 0, 0])
            self.assertEqual(levels[8:12], [0, 0, 1, 1])  # Toggle doble
            data = levels[12:]
            return int("".join(str(data[i]) for i in range(0, 32, 2)), 2)
        self.fail(protocol)

    def test_bad_data_is_rejected(self):
        for protocol, data in [("nec", 0x20DF10EE), ("rca", 0xF540AA),
                               ("kaseikyo", 0x40040100BCBC),
                               ("sirc12", 0x1000)]:
            with self.assertRaises(ValueError):
                m.encode(protocol, data)


CXX = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
STUBS = Path(__file__).resolve().parent / "pc_stubs"
# Lee "<n> <tiempos…>" por línea; imprime "<nombre> <portadora> <dirección>
# <comando> <repetición>". Con "beam", decodifica 20 000 tramas BugBeam al
# azar e imprime cuántas salieron como un protocolo de control.
PROGRAM = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "services/ir_frame.h"
#include "services/ir_protocol.h"

using namespace ir_protocol;

int main(int argc, char **argv) {
  static uint16_t d[ir_frame::MAX_DURATIONS];
  if (argc > 1 && strcmp(argv[1], "beam") == 0) {
    srand(1);
    unsigned hits = 0;
    for (int i = 0; i < 20000; ++i) {
      ir_frame::Frame f{};
      f.type = static_cast<ir_frame::Type>(rand() % 12);
      f.seq = rand();
      f.length = i % 8 ? rand() % (ir_frame::MAX_PAYLOAD + 1) : rand() % 4;
      for (unsigned j = 0; j < f.length; ++j) f.payload[j] = rand();
      const size_t n = ir_frame::encode(f, ir_frame::DEFAULT_TIMING, d,
                                        ir_frame::MAX_DURATIONS);
      hits += n == 0 || decode(d, n).variant != &UNKNOWN;
    }
    printf("%u\n", hits);
    return 0;
  }
  // "<nombre> <dirección> <comando> <toggle>" por línea → "<n> <tiempos…>".
  if (argc > 1 && strncmp(argv[1], "encode", 6) == 0) {
    char name[16];
    unsigned long a, c;
    int t;
    static uint16_t out[MAX_ENCODED];
    while (scanf("%15s %lu %lu %d", name, &a, &c, &t) == 4) {
      const Variant *v = byName(name);
      const Message m = {v ? v : &UNKNOWN, (uint32_t)a, (uint32_t)c, false};
      const size_t n = encode(m, t, out);
      if (n > MAX_ENCODED) return 1;
      printf("%u", (unsigned)n);
      for (size_t i = 0; i < n; ++i) printf(" %u", out[i]);
      if (argv[1][6] == 'r') { // "encoderepeat": + 2 repeticiones sostenidas
        static uint16_t rep[MAX_ENCODED];
        const Repeat r = encodeRepeat(m, t, out, n, rep);
        if (r.length > MAX_ENCODED) return 1;
        printf(" %u %lu %lu", (unsigned)r.length,
               (unsigned long)r.afterPressUs, (unsigned long)r.afterRepeatUs);
        for (size_t i = 0; i < r.length; ++i) printf(" %u", rep[i]);
      }
      printf("\n");
    }
    return 0;
  }
  if (argc > 1 && strcmp(argv[1], "names") == 0) {
    bool ok = byName("Otro") == nullptr && byName("nec") == nullptr;
    for (size_t i = 0; i < VARIANT_COUNT; ++i)
      ok = ok && byName(VARIANTS[i].name) == &VARIANTS[i];
    puts(ok ? "ok" : "fail");
    return 0;
  }
  unsigned n;
  while (scanf("%u", &n) == 1 && n <= ir_frame::MAX_DURATIONS) {
    for (unsigned i = 0; i < n; ++i) scanf("%hu", &d[i]);
    const Message m = decode(d, n);
    printf("%s %u %lu %lu %d\n", m.variant->name,
           (unsigned)m.variant->carrierHz, (unsigned long)m.address,
           (unsigned long)m.command, m.repeat);
  }
}
"""
# Lo que la app Infrarrojo de Flipper Zero muestra para cada código de la
# base (protocolo, dirección, comando), calculado a mano con su interpret().
FLIPPER = {
    "Samsung": ("Samsung32", 0x07, 0x02),
    "LG/Vizio": ("NEC", 0x04, 0x08),
    "Roku TV": ("NECext", 0xC7EA, 0xE817),
    "Sony": ("SIRC", 0x01, 0x15),
    "Hisense": ("NECext", 0xBF00, 0xF20D),
    "Toshiba": ("NEC", 0x40, 0x12),
    "Panasonic": ("Kaseikyo", 0x200280, 0x3D0),
    "Philips": ("RC6", 0x00, 0x0C),
    "Sharp": ("Sharp", 0x01, 0x16),  # No está en Flipper
    "RCA": ("RCA", 0xF, 0x2A),
    "Philips RC5": ("RC5", 0x00, 0x0C),
}


def random_data(protocol, r):
    """Datos válidos al azar, en el orden de ir_codes.CODES."""
    if protocol == "nec":  # NEC o NECext según la dirección
        c = r.getrandbits(8)
        return r.getrandbits(16) << 16 | c << 8 | c ^ 0xFF
    if protocol == "samsung32":
        a, c = r.getrandbits(8), r.getrandbits(8)
        return a << 24 | a << 16 | c << 8 | c ^ 0xFF
    if protocol == "kaseikyo":  # Fabricante y género de Panasonic
        b3, b4 = r.getrandbits(8), r.getrandbits(8)
        return int.from_bytes(bytes([0x40, 0x04, 0x01, b3, b4, 1 ^ b3 ^ b4]),
                              "big")
    if protocol == "sharp":  # Expansión 1, verificación 0
        return r.getrandbits(13) << 2 | 0b10
    if protocol == "rca":
        x = r.getrandbits(12)
        return x << 12 | x ^ 0xFFF
    return r.getrandbits(m.PROTOCOLS[protocol][1])


def pioneer(data):  # 40 kHz; Flipper: 8500/4225, 500/500/1500
    return m.pulse_distance(data, 32, (8500, 4225), 500, 500, 1500)


def bend(d, r):
    """El TSOP: marcas ±150 µs (y el espacio al revés) y jitter de ±40."""
    s = r.randint(-150, 150)
    return [min(max(1, x + (s if i % 2 == 0 else -s) + r.randint(-40, 40)),
                0xFFFF) for i, x in enumerate(d)]


@unittest.skipIf(CXX is None, "sin compilador de C++")
class IrProtocolTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        src = Path(cls.tmp.name) / "t.cpp"
        src.write_text(PROGRAM)
        cls.exe = Path(cls.tmp.name) / "t"
        services = m.OUTPUT.parent
        subprocess.run([CXX, "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        f"-I{STUBS}", f"-I{services.parent}", str(src),
                        str(services / "ir_protocol.cpp"),
                        str(services / "ir_frame.cpp"), "-o", str(cls.exe)],
                       check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_exe(self, *args, stdin=""):
        return subprocess.run([str(self.exe), *args], check=True, text=True,
                              capture_output=True, input=stdin).stdout

    def decode(self, *codes):
        lines = "".join(f"{len(d)} {' '.join(map(str, d))}\n" for d in codes)
        return [(name, int(hz), int(a), int(c), r == "1") for name, hz, a, c, r
                in (line.split() for line in self.run_exe(stdin=lines)
                    .splitlines())]

    def encode(self, *messages):
        """(nombre, dirección, comando, toggle) → tiempos de encode()."""
        lines = "".join(f"{n} {a} {c} {int(t)}\n" for n, a, c, t in messages)
        out = []
        for line in self.run_exe("encode", stdin=lines).splitlines():
            v = [int(x) for x in line.split()]
            self.assertEqual(len(v), v[0] + 1)
            out.append(v[1:])
        return out

    def test_encoder_like_tv_codes(self):
        # Una pulsación corta del botón aprendido es el código de TV-Gone sin
        # sus repeticiones extra: Sony con sus 3 tramas, Sharp con su par.
        got = self.encode(*((*FLIPPER[b], False) for b, _, _, _ in m.CODES))
        with mock.patch.object(m, "REPEATS", 0):
            for (brand, protocol, data, _), d in zip(m.CODES, got):
                with self.subTest(brand=brand):
                    self.assertEqual(d, m.encode(protocol, data))

    def test_encode_decode_round_trip(self):
        # Cada variante, al azar y con los dos toggles: decode(encode(m)) = m,
        # limpio y con el TSOP. Lo que se guarda como "parsed" se repite igual.
        r = random.Random(2)
        bits = {"NEC": (8, 8), "NECext": (16, 16), "NEC42": (13, 8),
                "NEC42ext": (26, 16), "Samsung32": (8, 8), "RC6": (8, 8),
                "RC5": (5, 6), "RC5X": (5, 6), "SIRC": (5, 7),
                "SIRC15": (8, 7), "SIRC20": (13, 7), "Kaseikyo": (26, 10),
                "RCA": (4, 8), "Pioneer": (8, 8), "Sharp": (5, 8)}
        messages = []
        for i in range(3000):
            name = sorted(bits)[i % len(bits)]
            a, c = (r.getrandbits(b) for b in bits[name])
            messages.append((name, a, c, i % 2))
        coded = self.encode(*messages)
        want = [(n, a, c) for n, a, c, _ in messages]
        for durations in (coded, [bend(d, r) for d in coded]):
            got = [g[0:1] + g[2:4] for g in self.decode(*durations)]
            # Un NECext/NEC42ext al azar que resulta tener sus inversos sale
            # como NEC/NEC42, igual que en Flipper.
            wrong = [(w, g) for w, g in zip(want, got) if w != g and not (
                w[0].endswith("ext") and g[0] == w[0][:-3])]
            self.assertEqual(wrong, [])

    def held(self, *messages):
        """Pulsación, repetición y sus silencios de encode/encodeRepeat."""
        lines = "".join(f"{n} {a} {c} {int(t)}\n" for n, a, c, t in messages)
        out = []
        for line in self.run_exe("encoderepeat", stdin=lines).splitlines():
            v = [int(x) for x in line.split()]
            press, rest = v[1:1 + v[0]], v[1 + v[0]:]
            self.assertEqual(len(rest), rest[0] + 3)
            out.append((press, rest[1], rest[2], rest[3:]))
        return out

    def test_hold_like_tv_codes(self):
        # Sostener = la pulsación y repeticiones con el ritmo de TV-Gone, que
        # manda cada código con REPEATS = 2 (silencios recortados a 65.5 ms).
        got = self.held(*((*FLIPPER[b], False) for b, _, _, _ in m.CODES))
        clip = lambda us: min(us, m.MAX_SILENCE_US)  # noqa: E731
        for (brand, protocol, data, _), (press, first, then, rep) in zip(
                m.CODES, got):
            with self.subTest(brand=brand):
                self.assertEqual(press + [clip(first)] + rep + [clip(then)] +
                                 rep, m.encode(protocol, data))

    def test_hold_pioneer_and_unknown(self):
        (press, first, then, rep), = self.held(("Pioneer", 4, 8, 0))
        frame = pioneer(0x20DF10EF) + [500, 500]  # Bit de paro en 0
        self.assertEqual(press, frame + [26000] + frame)
        self.assertEqual((first, then, rep), (26000, 26000, frame))
        self.assertEqual(self.held(("Otro", 0, 0, 0)), [([], 0, 0, [])])

    def test_encode_toggle_and_unknown(self):
        rc5, rc5t, rc6, rc6t, nec, nect = self.encode(
            ("RC5", 0, 12, 0), ("RC5", 0, 12, 1), ("RC6", 0, 12, 0),
            ("RC6", 0, 12, 1), ("NEC", 4, 8, 0), ("NEC", 4, 8, 1))
        self.assertNotEqual(rc5, rc5t)
        self.assertNotEqual(rc6, rc6t)
        self.assertEqual(nec, nect)  # Solo RC5 y RC6 tienen toggle
        self.assertEqual(self.encode(("Otro", 0, 0, 0)), [[]])

    def test_every_tv_code_like_flipper(self):
        got = self.decode(*(m.encode(p, d) for _, p, d, _ in m.CODES))
        for (brand, protocol, _, _), result in zip(m.CODES, got):
            with self.subTest(brand=brand):
                self.assertEqual(result, (*FLIPPER[brand][:1],
                                          m.PROTOCOLS[protocol][0],
                                          *FLIPPER[brand][1:], False))

    def test_tsop_distortion(self):
        # 20 000 tramas al azar: con el TSOP dan lo mismo que limpias.
        r = random.Random(1)
        protocols = sorted(m.PROTOCOLS) + ["pioneer"]
        clean = []
        for i in range(20000):
            protocol = protocols[i % len(protocols)]
            if protocol == "pioneer":  # Dirección y comando con su inverso
                a, c = r.getrandbits(8), r.getrandbits(8)
                clean.append(pioneer(a << 24 | (a ^ 0xFF) << 16 | c << 8 |
                                     c ^ 0xFF))
            else:
                clean.append(m.encode(protocol, random_data(protocol, r)))
        want = self.decode(*clean)
        got = self.decode(*(bend(d, r) for d in clean))
        self.assertNotIn("Otro", {w[0] for w in want})
        wrong = [(w, g) for w, g in zip(want, got) if w != g]
        self.assertEqual(wrong, [], f"{len(wrong)} distintas")

    def test_pioneer_is_not_nec(self):
        # Los bytes de un NEC (LG) y de un NECext (Roku): el segundo no es
        # Pioneer válido y Flipper no lo toma como NEC (preámbulo distinto).
        self.assertEqual(self.decode(pioneer(0x20DF10EF),
                                     pioneer(0x57E3E817)),
                         [("Pioneer", 40000, 0x04, 0x08, False),
                          ("Otro", 38000, 0, 0, False)])

    def test_rc5_and_rc5x(self):
        def rc5(bits):  # 1 = espacio y marca
            halves = []
            for b in bits:
                halves += [(0, 1), (1, 1)] if b else [(1, 1), (0, 1)]
            return m.biphase(halves, 889)
        body = [0, 1, 0, 1, 0] + [0, 0, 1, 1, 0, 0]  # A 0x0A, C 0x0C
        for first in ([1, 1, 0], [1, 1, 1], [1, 0, 0], [1, 0, 1]):
            with self.subTest(first=first):
                self.assertEqual(self.decode(rc5(first + body))[0],
                                 ("RC5" if first[1] else "RC5X", 36000, 0x0A,
                                  0x0C, False))

    def test_repeat_codes(self):
        self.assertEqual(self.decode(m.NEC_REPEAT,
                                     [4500, 4500, 550, 1650, 550]),
                         [("NEC", 38000, 0, 0, True),
                          ("Samsung32", 38000, 0, 0, True)])

    def test_bugbeam_is_never_a_remote(self):
        self.assertEqual(self.run_exe("beam").strip(), "0")

    def test_by_name(self):
        self.assertEqual(self.run_exe("names").strip(), "ok")

    def test_unknown_is_raw_at_38k(self):
        self.assertEqual(self.decode([1000, 300, 500], [9000], [],
                                     m.encode("nec", 0x20DF10EF)[:40]),
                         [("Otro", 38000, 0, 0, False)] * 4)


if __name__ == "__main__":
    unittest.main()
