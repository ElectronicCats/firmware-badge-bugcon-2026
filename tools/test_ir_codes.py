#!/usr/bin/env python3
"""
test_ir_codes.py — Pruebas en la PC de tools/ir_codes.py (F8.1): que
src/services/ir_codes.cpp esté al día y que cada código, decodificado con un
lector independiente de los codificadores, devuelva sus datos. También
compila src/services/ir_protocol.h (control remoto universal, F8.4) y revisa
que reconozca cada código con la portadora de la base.

Uso (biblioteca estándar; un compilador de C++ en el PATH para ir_protocol):
  python3 -m unittest tools/test_ir_codes.py -v
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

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
        # Pulsación y repeticiones (F8.3): NEC con su código de repetición,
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
# Lee "<n> <tiempos…>" por línea; imprime "<nombre> <portadora>".
PROGRAM = r"""
#include <stdio.h>
#include "services/ir_protocol.h"

int main() {
  unsigned n;
  while (scanf("%u", &n) == 1) {
    uint16_t d[2048];
    for (unsigned i = 0; i < n; ++i) scanf("%hu", &d[i]);
    const ir_protocol::Protocol &p = ir_protocol::recognize(d, n);
    printf("%s %u\n", p.name, (unsigned)p.carrierHz);
  }
}
"""
NAMES = {"nec": "NEC", "samsung32": "Samsung", "sirc12": "Sony",
         "kaseikyo": "Panasonic", "rc5": "RC5", "rc6": "RC6",
         "sharp": "Sharp", "rca": "RCA"}


@unittest.skipIf(CXX is None, "sin compilador de C++")
class IrProtocolTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        src = Path(cls.tmp.name) / "t.cpp"
        src.write_text(PROGRAM)
        cls.exe = Path(cls.tmp.name) / "t"
        subprocess.run([CXX, "-std=c++17", "-Wall", "-Werror",
                        f"-I{m.OUTPUT.parent.parent}", str(src), "-o",
                        str(cls.exe)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def recognize(self, *codes):
        lines = "".join(f"{len(d)} {' '.join(map(str, d))}\n" for d in codes)
        out = subprocess.run([str(self.exe)], check=True, text=True,
                             capture_output=True, input=lines).stdout
        return [(name, int(hz)) for name, hz in
                (line.split() for line in out.splitlines())]

    def test_every_tv_code(self):
        codes = [(protocol, m.encode(protocol, data))
                 for _, protocol, data, _ in m.CODES]
        for (protocol, _), got in zip(codes,
                                      self.recognize(*(d for _, d in codes))):
            with self.subTest(protocol=protocol):
                self.assertEqual(got, (NAMES[protocol],
                                       m.PROTOCOLS[protocol][0]))

    def test_tsop_distortion(self):
        # Marcas ~6 ciclos más largas o más cortas que lo que mandó el
        # control; Sharp (marca de 320 µs) puede salir como "Otro".
        for protocol in sorted(set(p for _, p, _, _ in m.CODES) - {"sharp"}):
            data = next(d for _, p, d, _ in m.CODES if p == protocol)
            d = m.encode(protocol, data)
            for delta in (170, -170):
                bent = [x + (delta if i % 2 == 0 else -delta)
                        for i, x in enumerate(d)]
                with self.subTest(protocol=protocol, delta=delta):
                    self.assertEqual(self.recognize(bent)[0][0],
                                     NAMES[protocol])

    def test_rc5_first_bits(self):
        def rc5(bits):  # Inicio, campo, toggle…: 1 = espacio y marca
            halves = []
            for b in bits:
                halves += [(0, 1), (1, 1)] if b else [(1, 1), (0, 1)]
            return m.biphase(halves, 889)
        for first in ([1, 1, 0], [1, 1, 1], [1, 0, 0], [1, 0, 1]):
            with self.subTest(first=first):
                self.assertEqual(self.recognize(rc5(first + [0, 1] * 5))[0],
                                 ("RC5", 36000))

    def test_unknown_is_raw_at_38k(self):
        self.assertEqual(self.recognize([1000, 300, 500], [9000], []),
                         [("Otro", 38000)] * 3)


if __name__ == "__main__":
    unittest.main()
